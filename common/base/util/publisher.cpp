/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/util/publisher.h"

#include <algorithm>
#include <cerrno>
#include <memory>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "common/base/util/text.h"

namespace util {

namespace {

// The path with the links of its directory resolved.
std::string getRealOutput(const std::string &path) {
  return joinPath(platform::getRealPath(getDirName(path)), getBaseName(path));
}

bool isNull(const std::string &path) {
  platform::FileInfo info, null;
  return platform::getFileInfo(path, true, info) &&
         platform::getFileInfo("/dev/null", true, null) &&
         info.device == null.device && info.file == null.file;
}

// Without slashes at the end, which would make the system follow a link.
std::string trimSlashes(std::string path) {
  while (path.size() > 1 && path.back() == '/')
    path.pop_back();
  return path;
}

// Whether the path ends in a name that a folder of its own can have; "x/.."
// and "/" do not.
bool hasFolderName(const std::string &path) {
  const std::string name = getBaseName(path);
  return !name.empty() && name != "." && name != "..";
}

// A relative path whose names stay below the folder.
bool isNameBelow(const std::string &path) {
  // A separator on Windows, and refused everywhere, so that a name means the
  // same on every system. ':' names a drive or a stream there.
  if (path.find('\\') != std::string::npos)
    return false;
#ifdef _WIN32
  if (path.find(':') != std::string::npos)
    return false;
#endif

  for (size_t start = 0;;) {
    const size_t end = path.find('/', start);
    const std::string name = path.substr(start, end - start);
    if (name.empty() || name == "." || name == ".." ||
        name.find('\0') != std::string::npos)
      return false;
    if (end == std::string::npos)
      return true;
    start = end + 1;
  }
}

// A name in the folder of 'path' that nothing has: '.<name>.<kind>-<random>'.
bool makeTemporaryName(const std::string &path, const char *kind,
                       std::string &name) {
  uint8_t random[8];
  if (!platform::getRandomBytes(random, sizeof(random))) {
    errno = EIO;
    return false;
  }
  name = joinPath(getDirName(path), "." + getBaseName(path) + "." + kind +
                                        "-" + toHex(random, sizeof(random)));
  platform::FileInfo info;
  if (platform::getFileInfo(name, false, info)) {
    errno = EEXIST;
    return false;
  }
  return errno == ENOENT;
}

bool writeNewFile(const std::string &path, const Bytes &data) {
  platform::FileWriter writer;
  return writer.create(path, 0666) &&
         writer.write(data.data(), data.size()) && writer.close();
}

// Writes the folder at 'path', which must not exist, with its files.
bool writeFolder(const std::string &path,
                 const std::vector<Publisher::File> &files,
                 std::string &reason) {
  for (const Publisher::File &file : files) {
    if (!isNameBelow(file.path)) {
      reason = "bad file name '" + file.path + "'";
      return false;
    }

    for (size_t slash = file.path.find('/'); slash != std::string::npos;
         slash = file.path.find('/', slash + 1)) {
      if (!platform::makeDirectory(
              joinPath(path, file.path.substr(0, slash)), 0777) &&
          errno != EEXIST) {
        reason = platform::getErrorMessage(errno);
        return false;
      }
    }

    // Fails also for two names that the file system takes for one.
    if (!writeNewFile(joinPath(path, file.path), file.data)) {
      reason = "cannot write '" + file.path +
               "': " + platform::getErrorMessage(errno);
      return false;
    }
  }

  return true;
}

typedef std::pair<uint64_t, uint64_t> FileIdentity;

FileIdentity getIdentity(const platform::FileInfo &info) {
  return FileIdentity(info.device, info.file);
}

void addRemoveError(const std::string &path, const std::string &reason,
                    std::string &error) {
  const std::string name = "\"" + escape(path) + "\"";
  if (error.find("cannot remove " + name) == std::string::npos)
    error += "; cannot remove " + name + ": " + escape(reason);
}

} // unnamed namespace

// A file system can give the number of a removed file to the next one, so the
// time of modification counts too. Renaming a file or a folder does not change
// it. Of a folder this recognizes the folder itself: what another process
// changes further down in it is not seen.
struct Publisher::Stamp {
  Stamp() : type(platform::FILE_NONE), time(0) {}
  explicit Stamp(const platform::FileInfo &info)
      : identity(getIdentity(info)), type(info.type),
        time(info.modificationTime) {}

  bool matches(const platform::FileInfo &info) const {
    return identity == getIdentity(info) && type == info.type &&
           time == info.modificationTime;
  }

  // Deletes the entry at 'path' if it still is the one that is meant; another
  // one is left alone. False, with a reason, if it cannot be deleted.
  bool remove(const std::string &path, std::string &reason) const {
    platform::FileInfo info;
    if (!platform::getFileInfo(path, false, info)) {
      if (errno == ENOENT)
        return true;
    } else {
      if (!matches(info))
        return true;
      if (type == platform::FILE_DIRECTORY ? removeTree(path)
                                           : platform::removeFile(path))
        return true;
    }

    reason = platform::getErrorMessage(errno);
    return false;
  }

  Identity identity;
  platform::FileType type;
  int64_t time; // of the last modification, in nanoseconds
};

// A product on its way to its destination. What was not put there and the old
// product that was moved away are deleted with it.
struct Publisher::Product {
  explicit Product(const std::string &path) : path(path), placed(false) {}
  ~Product() {
    std::string reason;
    if (!staged.empty())
      removeTree(staged);
    if (!aside.empty())
      old.remove(aside, reason);
  }
  Product(const Product &) = delete;
  Product &operator=(const Product &) = delete;

  std::string path;
  // A file that is renamed over its destination in one step, or else a new
  // file or folder under the name 'staged'.
  std::unique_ptr<OutputFile> output;
  std::string staged;
  std::string aside; // where the old product is
  // What was put into place, and what was moved to 'aside'.
  Stamp stamp, old;
  bool placed;
};

Publisher::Publisher(const std::vector<std::string> &folders,
                     const std::vector<std::string> &inputs,
                     const std::string &protectedName)
    : protectedName(protectedName) {
  platform::FileInfo info;
  for (const std::string &folder : folders) {
    protectedFolders.push_back(platform::getRealPath(folder));
    if (platform::getFileInfo(folder, true, info))
      protectedIdentities.push_back(Identity(info.device, info.file));
  }

  for (const std::string &input : inputs) {
    if (platform::getFileInfo(input, true, info))
      this->inputs.push_back(Identity(info.device, info.file));
    // The name that was given, and what it leads to.
    neededPaths.push_back(getRealOutput(platform::getAbsolutePath(input)));
    neededPaths.push_back(platform::getRealPath(input));
  }
  neededPaths.insert(neededPaths.end(), protectedFolders.begin(),
                     protectedFolders.end());
}

bool Publisher::isSafe(const std::string &path) const {
  const std::string real = getRealOutput(path);

  for (const std::string &folder : protectedFolders)
    if (real == folder || startsWith(real, folder + "/"))
      return false;

  // By the files too, as a file system can ignore the case of names.
  platform::FileInfo info;
  for (std::string folder = real;;) {
    if (platform::getFileInfo(folder, true, info) &&
        std::find(protectedIdentities.begin(), protectedIdentities.end(),
                  Identity(info.device, info.file)) !=
            protectedIdentities.end())
      return false;
    const std::string parent = getDirName(folder);
    if (parent == folder)
      break;
    folder = parent;
  }

  return !platform::getFileInfo(path, true, info) ||
         std::find(inputs.begin(), inputs.end(),
                   Identity(info.device, info.file)) == inputs.end();
}

bool Publisher::checkDistinct(const std::vector<std::string> &paths,
                              std::string &error) const {
  std::set<std::string> names;
  for (const std::string &path : paths) {
    if (!isNull(path) && !names.insert(getRealOutput(path)).second) {
      error = "two outputs are the file \"" + escape(path) + "\"";
      return false;
    }
  }

  return true;
}

bool Publisher::check(const std::string &path, std::string &error) const {
  if (isSafe(path))
    return true;
  error = "the output \"" + escape(path) + "\" is an input or inside of " +
          protectedName;
  return false;
}

bool Publisher::holdsNeeded(const std::string &path) const {
  platform::FileInfo folder, info;
  if (!platform::getFileInfo(path, false, folder) ||
      folder.type != platform::FILE_DIRECTORY)
    return false;
  const std::string real = getRealOutput(path);

  for (std::string needed : neededPaths) {
    if (startsWith(needed, real + "/"))
      return true;
    // By the files too, as a file system can ignore the case of names.
    for (;;) {
      const std::string parent = getDirName(needed);
      if (parent == needed)
        break;
      needed = parent;
      if (platform::getFileInfo(needed, true, info) &&
          info.device == folder.device && info.file == folder.file)
        return true;
    }
  }

  return false;
}

bool Publisher::mayReplace(const std::string &folder,
                           std::string &error) const {
  if (holdsNeeded(folder)) {
    error = getHoldsError(folder);
    return false;
  }
  // Without a check, a folder can still appear while the products are written.
  if (!folderCheck) {
    error = "cannot write \"" + escape(folder) + "\": it is a folder";
    return false;
  }
  return folderCheck(folder, error);
}

std::vector<bool>
Publisher::findNested(const std::vector<std::string> &paths) const {
  // Each path by the name that was given and with the links of its directory
  // resolved: a link among the products can lead one of them out of another
  // one. And by the files, as a file system can ignore the case of names.
  std::set<std::string> names;
  std::set<Identity> identities;
  platform::FileInfo info;

  for (const std::string &path : paths) {
    // "x/.." is no product; it would seem to hold everything beside it.
    if (isNull(path) || !hasFolderName(path))
      continue;
    names.insert(platform::getAbsolutePath(path));
    names.insert(getRealOutput(path));
    if (platform::getFileInfo(path, false, info))
      identities.insert(getIdentity(info));
  }

  const auto isProduct = [&](const std::string &folder) {
    if (names.count(folder))
      return true;
    for (const bool follow : {false, true})
      if (platform::getFileInfo(folder, follow, info) &&
          identities.count(getIdentity(info)))
        return true;
    return false;
  };

  std::vector<bool> nested(paths.size(), false);
  for (size_t i = 0; i < paths.size(); ++i) {
    if (isNull(paths[i]))
      continue;
    for (std::string folder : {platform::getAbsolutePath(paths[i]),
                               getRealOutput(paths[i])}) {
      for (std::string parent = getDirName(folder);
           !nested[i] && parent != folder; parent = getDirName(folder)) {
        folder = parent;
        nested[i] = isProduct(folder);
      }
    }
  }

  return nested;
}

bool Publisher::checkProducts(const std::vector<std::string> &paths,
                              std::string &error) const {
  if (!checkDistinct(paths, error))
    return false;

  const std::vector<bool> nested = findNested(paths);
  for (size_t i = 0; i < paths.size(); ++i) {
    if (nested[i]) {
      error =
          "the output \"" + escape(paths[i]) + "\" is inside of another one";
      return false;
    }
    if (!isNull(paths[i]) && holdsNeeded(paths[i])) {
      error = getHoldsError(paths[i]);
      return false;
    }
  }

  return true;
}

std::string Publisher::getHoldsError(const std::string &folder) const {
  return "the output \"" + escape(folder) + "\" has an input or " +
         protectedName + " inside";
}

bool Publisher::rename(const std::string &from, const std::string &to) const {
  return (!beforeRename || beforeRename(from, to)) &&
         platform::renameFile(from, to);
}

bool Publisher::moveAway(Product &product, std::string &error) const {
  const auto fail = [&](const std::string &reason) {
    error = "cannot write \"" + escape(product.path) + "\": " + escape(reason);
    return false;
  };

  platform::FileInfo info;
  if (!platform::getFileInfo(product.path, false, info))
    return errno == ENOENT || fail(platform::getErrorMessage(errno));

  // What is there can have changed since the product was written.
  if (info.type == platform::FILE_DIRECTORY) {
    if (!mayReplace(product.path, error))
      return false;
  } else if (info.type != platform::FILE_REGULAR &&
             info.type != platform::FILE_SYMLINK) {
    return fail("not a file or a folder");
  }
  // Again after the folder check, which can take a while.
  if (!check(product.path, error))
    return false;
  if (holdsNeeded(product.path)) {
    error = getHoldsError(product.path);
    return false;
  }

  std::string aside;
  if (!makeTemporaryName(product.path, "old", aside) ||
      !rename(product.path, aside))
    return fail(platform::getErrorMessage(errno));

  // Only what was checked may be deleted later.
  platform::FileInfo moved;
  if (!platform::getFileInfo(aside, false, moved) ||
      !Stamp(info).matches(moved)) {
    platform::FileInfo other;
    if (!platform::getFileInfo(product.path, false, other) &&
        platform::renameFile(aside, product.path))
      return fail("it was replaced by something else");
    return fail("it was replaced by something else, which is now at '" + aside +
                "'");
  }

  product.aside = aside;
  product.old = Stamp(info);
  return true;
}

bool Publisher::putInPlace(Product &product, std::string &error) const {
  std::string reason;
  const auto fail = [&] {
    error = "cannot write \"" + escape(product.path) + "\": " + escape(reason);
    return false;
  };
  const auto failWithErrno = [&] {
    reason = platform::getErrorMessage(errno);
    return fail();
  };

  const std::string source =
      product.output ? product.output->getTemporaryPath() : product.staged;
  platform::FileInfo info;
  if (!platform::getFileInfo(source, false, info))
    return failWithErrno();
  product.stamp = Stamp(info);

  if (product.output) {
    if (beforeRename && !beforeRename(source, product.path))
      return failWithErrno();
    if (!product.output->commit(reason))
      return fail();
  } else {
    if (!moveAway(product, error))
      return false;
    if (!rename(product.staged, product.path))
      return failWithErrno();
    product.staged.clear();
  }

  // Closing the file can set the time once more, on Windows and on some
  // network file systems.
  platform::FileInfo placed;
  if (platform::getFileInfo(product.path, false, placed) &&
      getIdentity(placed) == product.stamp.identity)
    product.stamp = Stamp(placed);
  return true;
}

bool Publisher::stage(const std::vector<File> &files,
                      const std::vector<Folder> &folders,
                      std::vector<std::unique_ptr<Product>> &products,
                      std::string &error) const {
  std::string reason;

  const auto fail = [&](const std::string &path) {
    error = "cannot write \"" + escape(path) + "\": " + escape(reason);
    return false;
  };
  // The kind of file at the destination; FILE_NONE if there is none.
  const auto getType = [](const std::string &path) {
    platform::FileInfo info;
    return platform::getFileInfo(path, false, info) ? info.type
                                                    : platform::FILE_NONE;
  };

  for (const File &file : files) {
    if (isNull(file.path))
      continue;
    if (!check(file.path, error))
      return false;
    products.emplace_back(new Product(file.path));
    Product *const product = products.back().get();

    // A folder in the place of a file is moved away like one of a folder.
    if (folderCheck && getType(trimSlashes(file.path)) ==
                           platform::FILE_DIRECTORY) {
      product->path = trimSlashes(file.path);
      if (!mayReplace(product->path, error))
        return false;
      std::string staged;
      if (!makeTemporaryName(product->path, "tmp", staged)) {
        reason = platform::getErrorMessage(errno);
        return fail(file.path);
      }
      product->staged = staged;
      if (!writeNewFile(staged, file.data)) {
        reason = platform::getErrorMessage(errno);
        return fail(file.path);
      }
    } else {
      product->output.reset(new OutputFile);
      if (!product->output->open(file.path, true, inputs, reason))
        return fail(file.path);
      if (!product->output->write(file.data.data(), file.data.size())) {
        reason = "write error";
        return fail(file.path);
      }
    }
  }

  for (const Folder &folder : folders) {
    const std::string path = trimSlashes(folder.path);
    if (!hasFolderName(path) || isNull(path)) {
      reason = "not a name for a folder";
      return fail(path);
    }
    if (!check(path, error))
      return false;

    const platform::FileType type = getType(path);
    if (type == platform::FILE_DIRECTORY) {
      if (!folderCheck) {
        reason = "it is a folder";
        return fail(path);
      }
      if (!mayReplace(path, error))
        return false;
    } else if (type == platform::FILE_OTHER) {
      reason = "not a file or a folder";
      return fail(path);
    }

    products.emplace_back(new Product(path));
    Product *const product = products.back().get();
    std::string staged;
    if (!makeTemporaryName(path, "tmp", staged) ||
        !platform::makeDirectory(staged, 0777)) {
      reason = platform::getErrorMessage(errno);
      return fail(path);
    }
    product->staged = staged;
    if (!writeFolder(staged, folder.files, reason))
      return fail(path);
  }

  return true;
}

bool Publisher::commit(std::vector<std::unique_ptr<Product>> &products,
                       std::string &error) const {
  std::set<Identity> committed;
  for (const std::unique_ptr<Product> &product : products) {
    // A file system can take two names for one, such as by ignoring case; the
    // second product would replace the first. Hard links and symbolic links are
    // replaced and are no such case.
    platform::FileInfo info;
    if (platform::getFileInfo(product->path, false, info) &&
        committed.count(getIdentity(info))) {
      error = "the file system takes \"" + escape(product->path) +
              "\" and another output for one file";
      return false;
    }
    if (!putInPlace(*product, error))
      return false;
    product->placed = true;
    committed.insert(product->stamp.identity);
  }

  // The old products go when all new ones are in place.
  for (const std::unique_ptr<Product> &product : products) {
    std::string reason;
    if (product->aside.empty())
      continue;
    if (!product->old.remove(product->aside, reason)) {
      error = "cannot remove \"" + escape(product->aside) + "\": " +
              escape(reason);
      return false;
    }
    product->aside.clear();
  }

  return true;
}

void Publisher::discard(std::vector<std::unique_ptr<Product>> &products,
                        std::string &error) const {
  for (const std::unique_ptr<Product> &product : products) {
    std::string reason;
    if (product->placed && !product->stamp.remove(product->path, reason))
      addRemoveError(product->path, reason, error);
    if (!product->staged.empty() && !removeTree(product->staged))
      addRemoveError(product->staged, platform::getErrorMessage(errno), error);
    if (!product->aside.empty() &&
        !product->old.remove(product->aside, reason))
      addRemoveError(product->aside, reason, error);
  }
}

bool Publisher::publish(const std::vector<File> &files,
                        const std::vector<Folder> &folders,
                        std::string &error) const {
  if (folderCheck || !folders.empty()) {
    std::vector<std::string> paths;
    for (const File &file : files)
      paths.push_back(trimSlashes(file.path));
    for (const Folder &folder : folders)
      paths.push_back(trimSlashes(folder.path));
    if (!checkProducts(paths, error))
      return false;
  }

  std::vector<std::unique_ptr<Product>> products;
  if (!stage(files, folders, products, error)) {
    discard(products, error);
    return false;
  }

  if (beforeCommit)
    beforeCommit();

  platform::SignalBlock signals;
  const bool done = commit(products, error);
  if (!done)
    discard(products, error);

  // Deletes what is left over while the signals are still held back.
  products.clear();
  return done;
}

void Publisher::removeStale(const std::vector<std::string> &paths) const {
  std::vector<std::string> trimmed;
  std::vector<bool> nested(paths.size(), false);
  if (folderCheck) {
    for (const std::string &path : paths)
      trimmed.push_back(trimSlashes(path));
    // One inside of another product goes with that one, or stays: a link there
    // could lead to what is no product.
    nested = findNested(trimmed);
  }

  for (size_t i = 0; i < paths.size(); ++i) {
    const std::string &path = folderCheck ? trimmed[i] : paths[i];
    platform::FileInfo info;
    std::string error;
    if (nested[i] || !platform::getFileInfo(path, false, info))
      continue;
    // Never a device or another special file, such as /dev/null.
    if ((info.type == platform::FILE_REGULAR ||
         info.type == platform::FILE_SYMLINK) &&
        !isNull(path) && isSafe(path))
      platform::removeFile(path);
    else if (info.type == platform::FILE_DIRECTORY && folderCheck &&
             hasFolderName(path) && isSafe(path) && mayReplace(path, error))
      removeTree(path);
  }
}

} // namespace util
