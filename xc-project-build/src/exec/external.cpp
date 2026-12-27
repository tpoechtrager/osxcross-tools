/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "exec/external.h"

#include "plan/paths.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exec {
namespace {

bool hasMagic(const std::string &path) {
  util::Bytes start;

  if (!util::readRegularFileStart(path, start, 10, /*followLinks=*/false))
    return false;

  const std::string text = util::toString(start);
  return util::startsWith(text, "NIBArchive") ||
         util::startsWith(text, "bplist");
}

bool isDictionary(const std::string &path) {
  util::Bytes content;
  plist::Value value;
  return util::readRegularFile(path, content) &&
         plist::parse(util::toString(content), value) && value.isDict();
}

// The files below a directory, relative to it. False for a link or a special
// file, which a product must not have.
bool listFiles(const std::string &dir, const std::string &prefix,
               std::vector<std::string> &files, std::string &bad) {
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(dir, entries)) {
    bad = dir;
    return false;
  }

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path = util::joinPath(dir, entry.name);

    if (entry.name.find('\n') != std::string::npos) {
      bad = path;
      return false;
    }

    if (entry.type == platform::FILE_REGULAR) {
      files.push_back(prefix + entry.name);
    } else if (entry.type != platform::FILE_DIRECTORY ||
               !listFiles(path, prefix + entry.name + "/", files, bad)) {
      if (bad.empty())
        bad = path;

      return false;
    }
  }

  return true;
}

platform::FileType getType(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, /*followLinks=*/false, info)
             ? info.type
             : platform::FILE_NONE;
}

bool isEmptyFile(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, /*followLinks=*/false, info) &&
         info.size == 0;
}

// The files of a product that was written as it has to be; a file product is
// one empty name. False with a message that names the program.
bool checkProduct(const plan::ExternalProduct &product,
                  const std::string &program, std::vector<std::string> &files,
                  std::string &error) {
  const std::string &path = product.staged;
  const platform::FileType type = getType(path);
  const auto missing = [&](const std::string &file) {
    error = "'" + program + "' did not write '" + file + "'";
    return false;
  };
  const auto wrong = [&](const std::string &file, const std::string &what) {
    error = "'" + program + "' wrote '" + file + "', which is not " + what;
    return false;
  };

  if (product.type == plan::ExternalProduct::TREE) {
    std::string bad;

    if (type != platform::FILE_DIRECTORY)
      return wrong(path, "a directory");

    return listFiles(path, std::string(), files, bad) ||
           wrong(bad, "a file or directory");
  }

  if (type == platform::FILE_NONE || (type == platform::FILE_REGULAR &&
                                      isEmptyFile(path)))
    return missing(path);

  if (product.type == plan::ExternalProduct::PLIST) {
    if (type != platform::FILE_REGULAR || !isDictionary(path))
      return wrong(path, "a property list with a dictionary");

    files.push_back(std::string());
    return true;
  }

  if (type == platform::FILE_REGULAR &&
      product.type == plan::ExternalProduct::NIB) {
    if (!hasMagic(path))
      return wrong(path, "a NIB file");

    files.push_back(std::string());
    return true;
  }

  std::string bad;

  if (type != platform::FILE_DIRECTORY)
    return wrong(path, product.type == plan::ExternalProduct::NIB
                           ? "a NIB file"
                           : "a compiled storyboard");

  if (!listFiles(path, std::string(), files, bad))
    return wrong(bad, "a file or directory");

  if (product.type == plan::ExternalProduct::STORYBOARDC) {
    const std::string info = util::joinPath(path, "Info.plist");

    if (getType(info) == platform::FILE_NONE)
      return missing(info);

    if (!isDictionary(info))
      return wrong(info, "a property list with a dictionary");
  }

  bool found = false;

  for (const std::string &file : files) {
    // --flatten NO keeps the XML source beside the compiled objects.
    if (!util::endsWith(file, ".nib") ||
        util::getBaseName(file) == "designable.nib")
      continue;

    found = true;

    if (isEmptyFile(util::joinPath(path, file)))
      return missing(util::joinPath(path, file));

    if (!hasMagic(util::joinPath(path, file)))
      return wrong(util::joinPath(path, file), "a NIB file");
  }

  return found || product.type == plan::ExternalProduct::STORYBOARDC ||
         missing(util::joinPath(path, "*.nib"));
}

// Copies a file to a place in root. Links on the way are not followed, and
// only a file is replaced.
bool publishFile(const std::string &from, const std::string &to,
                 const std::string &root, std::string &error) {
  for (std::string path = util::getDirName(to);
       path != root && plan::isIn(path, root); path = util::getDirName(path)) {
    if (util::isSymlink(path)) {
      error = "'" + path + "' is in the way: it is a link";
      return false;
    }
  }

  if (!util::makeDirectories(util::getDirName(to))) {
    error = "unable to create '" + util::getDirName(to) +
            "': " + platform::getErrorMessage(errno);
    return false;
  }

  const platform::FileType type = getType(to);

  if (type != platform::FILE_NONE && type != platform::FILE_REGULAR) {
    error = "'" + to + "' is in the way: it is not a file";
    return false;
  }

  if ((type == platform::FILE_REGULAR && !platform::removeFile(to)) ||
      !platform::copyFile(from, to, 0644)) {
    error = "unable to write '" + to + "': " +
            platform::getErrorMessage(errno);
    return false;
  }

  return true;
}

} // unnamed namespace

bool isReallyIn(const std::string &path, const std::string &dir) {
  if (dir.empty() || path == dir || !plan::isIn(path, dir))
    return false;

  const std::string parent = util::getDirName(path);
  return util::getRealPath(parent) ==
         util::getRealPath(dir) + parent.substr(dir.size());
}

std::vector<std::string> getPublishedFiles(const plan::Step &step) {
  std::vector<std::string> files;
  util::Bytes content;

  if (step.external.publishRoot.empty() ||
      !util::readFile(step.external.manifest, content))
    return files;

  const std::string text = util::toString(content);

  for (size_t start = 0; start < text.size();) {
    size_t end = text.find('\0', start);

    if (end == std::string::npos)
      end = text.size();

    const std::string path = text.substr(start, end - start);

    // Only what a run can have published.
    if (plan::isIn(path, step.external.publishRoot) &&
        path.find("/../") == std::string::npos)
      files.push_back(path);

    start = end + 1;
  }

  return files;
}

bool hasPublishedFiles(const plan::Step &step) {
  if (step.external.publishRoot.empty())
    return true;

  if (!util::pathExists(step.external.manifest))
    return false;

  for (const std::string &path : getPublishedFiles(step)) {
    if (!util::pathExists(path))
      return false;
  }

  return true;
}

void removeEmptyProductDirs(const std::string &path) {
  // The nearest directory that is a compiled product.
  std::string product = util::getDirName(path);

  while (!util::endsWith(product, ".nib") &&
         !util::endsWith(product, ".storyboardc")) {
    const std::string parent = util::getDirName(product);

    if (parent == product || parent == ".")
      return;

    product = parent;
  }

  // Fails while a file is left.
  for (std::string dir = util::getDirName(path);
       plan::isIn(dir, product) && platform::removeDirectory(dir);
       dir = util::getDirName(dir)) {
  }
}

bool prepareExternalRun(const plan::Step &step, const std::string &tempDir,
                        const std::function<bool(const std::string &)>
                            &isOtherOutput,
                        std::string &error) {
  const plan::ExternalRun &run = step.external;

  for (const std::string &path : getPublishedFiles(step)) {
    // A step that has the path now keeps its file.
    if (getType(path) == platform::FILE_NONE || isOtherOutput(path))
      continue;

    if (!isReallyIn(path, run.publishRoot) || util::isDirectory(path)) {
      error = "'" + path + "' is in the way, and not a file of this step";
      return false;
    }

    if (!platform::removeFile(path)) {
      error = "unable to remove '" + path + "': " +
              platform::getErrorMessage(errno);
      return false;
    }

    removeEmptyProductDirs(path);
  }

  if (!util::makeDirectories(util::getDirName(run.scratch)) ||
      !isReallyIn(run.scratch, tempDir)) {
    error = "'" + run.scratch + "' is not in the directory of the target";
    return false;
  }

  if (!run.leftOut.empty())
    platform::removeFile(run.leftOut);

  if (!util::removeTree(run.scratch) ||
      !util::makeDirectories(run.stagedRoot)) {
    error = "unable to empty '" + run.scratch + "': " +
            platform::getErrorMessage(errno);
    return false;
  }

  for (const plan::ExternalProduct &product : run.products)
    util::makeDirectories(util::getDirName(product.staged));

  return true;
}

// "warning: Left out: ..." lines and the line with their number.
void writeLeftOut(const std::string &path, const std::string &output) {
  std::string lines;

  for (size_t start = 0; start < output.size();) {
    size_t end = output.find('\n', start);

    if (end == std::string::npos)
      end = output.size();

    const std::string line = output.substr(start, end - start);

    if (line.find("Left out: ") != std::string::npos ||
        util::endsWith(line, " left out."))
      lines += line + "\n";

    start = end + 1;
  }

  if (!lines.empty())
    util::writeFile(path, util::toBytes(lines));
}

bool finishExternalRun(const plan::Step &step,
                       const std::function<bool(const std::string &)>
                           &isOtherOutput,
                       std::string &error) {
  const plan::ExternalRun &run = step.external;
  const std::string &program = step.command[0];
  // Source and destination of each file to publish.
  std::vector<std::pair<std::string, std::string>> copies;

  for (const plan::ExternalProduct &product : run.products) {
    std::vector<std::string> files;

    // A link in the way of a product could lead out of the private directory.
    if (util::pathExists(product.staged) &&
        !isReallyIn(product.staged, run.scratch)) {
      error = "'" + program + "' wrote '" + product.staged +
              "' through a link";
      return false;
    }

    if (!checkProduct(product, program, files, error))
      return false;

    if (product.path.empty())
      continue;

    for (const std::string &file : files)
      copies.push_back(std::make_pair(
          file.empty() ? product.staged : util::joinPath(product.staged, file),
          file.empty() ? product.path : util::joinPath(product.path, file)));
  }

  for (const std::string &name : run.strings) {
    const std::string staged = util::joinPath(run.stagedRoot, name);

    if (getType(staged) != platform::FILE_REGULAR || isEmptyFile(staged) ||
        !isReallyIn(staged, run.scratch)) {
      error = "'" + program + "' did not write '" + staged + "'";
      return false;
    }

    copies.push_back(
        std::make_pair(staged, util::joinPath(run.publishRoot, name)));
  }

  if (run.publishRoot.empty())
    return true;

  for (const auto &copy : copies) {
    if (isOtherOutput(copy.second)) {
      error = "Multiple commands produce '" + copy.second + "': '" + program +
              "' and another step";
      return false;
    }
  }

  // Before the first copy, so that the next run also removes a part of them.
  std::string manifest;

  for (const auto &copy : copies)
    // Each path ends with a NUL, which no file name can have.
    manifest += copy.second + '\0';

  if (!util::writeFile(run.manifest, util::toBytes(manifest))) {
    error = "unable to write '" + run.manifest + "'";
    return false;
  }

  for (const auto &copy : copies) {
    if (!publishFile(copy.first, copy.second, run.publishRoot, error))
      return false;
  }

  return true;
}

} // namespace exec
