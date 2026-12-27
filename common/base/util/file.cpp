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

#include "common/base/util/file.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/glob.h"

namespace util {

bool readFile(const std::string &path, Bytes &data) {
  return platform::readFile(path, data);
}

bool readRegularFile(const std::string &path, Bytes &data) {
  return platform::readRegularFile(path, data);
}

bool readRegularFile(const std::string &path, Bytes &data, size_t limit,
                     bool followLinks) {
  const size_t count = limit < static_cast<size_t>(-1) ? limit + 1 : limit;
  Bytes read;

  if (!platform::readRegularFileStart(path, read, count, followLinks))
    return false;

  if (read.size() > limit) {
    errno = EFBIG;
    return false;
  }

  data.swap(read);
  return true;
}

bool readRegularFileStart(const std::string &path, Bytes &data, size_t count,
                          bool followLinks) {
  return platform::readRegularFileStart(path, data, count, followLinks);
}

bool replaceFile(const std::string &path, const Bytes &data,
                 const std::vector<platform::Attribute> &attributes) {
  return replaceFile(
      path,
      [&data](platform::FileWriter &writer) {
        return writer.write(data.data(), data.size());
      },
      attributes);
}

bool replaceFile(const std::string &path,
                 const std::function<bool(platform::FileWriter &)> &content,
                 const std::vector<platform::Attribute> &attributes) {
  const std::string target = getRealPath(path);
  platform::FileInfo info;
  const bool exists = platform::getFileInfo(target, true, info);

  if (!exists && errno != ENOENT)
    return false;

  uint8_t random[8];

  if (!platform::getRandomBytes(random, sizeof(random)))
    return false;

  // Not made of the name of the file, which may be as long as it can be.
  const std::string temporary =
      joinPath(getDirName(target), ".cstemp." + toHex(random, sizeof(random)));
  platform::SignalBlock block;

  if (!platform::createReplacement(exists ? target : std::string(), temporary,
                                   content, attributes))
    return false;

  if (platform::renameFileOver(temporary, target))
    return true;

  const int error = errno;
  platform::removeFile(temporary);
  errno = error;
  return false;
}

bool writeFile(const std::string &path, const Bytes &data) {
  return platform::writeFile(path, data);
}

bool isDirectory(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, true, info) &&
         info.type == platform::FILE_DIRECTORY;
}

bool isRegularFile(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, true, info) &&
         info.type == platform::FILE_REGULAR;
}

bool isSymlink(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info) &&
         info.type == platform::FILE_SYMLINK;
}

bool isExecutable(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, true, info) &&
         info.type == platform::FILE_REGULAR && (info.mode & 0111);
}

bool pathExists(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info);
}

bool readLink(const std::string &path, std::string &target) {
  return platform::readLink(path, target);
}

bool listDirectory(const std::string &path, std::vector<std::string> &names) {
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(path, entries))
    return false;

  std::vector<std::string> result;

  for (const platform::DirectoryEntry &entry : entries)
    result.push_back(entry.name);

  names.swap(result);
  return true;
}

bool makeDirectory(const std::string &path) {
  return platform::makeDirectory(path, 0755) ||
         (errno == EEXIST && isDirectory(path));
}

bool makeDirectories(const std::string &path) {
  if (path.empty() || isDirectory(path))
    return true;

  const std::string parent = getDirName(path);

  if (parent != path && parent != "." && !makeDirectories(parent))
    return false;

  return makeDirectory(path);
}

bool removeTree(const std::string &path) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info))
    return errno == ENOENT;

  if (info.type != platform::FILE_DIRECTORY)
    return platform::removeFile(path);

  std::vector<std::string> names;

  if (!listDirectory(path, names))
    return false;

  for (const std::string &name : names) {
    if (!removeTree(joinPath(path, name)))
      return false;
  }

  return platform::removeDirectory(path);
}

namespace {

bool isExcluded(const std::string &name,
                const std::vector<std::string> &excludes) {
  for (const std::string &pattern : excludes) {
    if (matchGlob(pattern, name))
      return true;
  }

  return false;
}

} // unnamed namespace

bool copyTree(const std::string &from, const std::string &to,
              const std::vector<std::string> &excludes) {
  platform::FileInfo info;

  if (!platform::getFileInfo(from, false, info))
    return false;

  if (info.type == platform::FILE_SYMLINK) {
    std::string target;
    return platform::readLink(from, target) &&
           platform::makeSymlink(target, to);
  }

  if (info.type != platform::FILE_DIRECTORY)
    return platform::copyFile(from, to, info.mode);

  std::vector<std::string> names;

  if (!listDirectory(from, names) || !platform::makeDirectory(to, 0700))
    return false;

  for (const std::string &name : names) {
    if (!isExcluded(name, excludes) &&
        !copyTree(joinPath(from, name), joinPath(to, name), excludes))
      return false;
  }

  // The mode comes last, as it may not allow writing.
  return platform::setMode(to, info.mode);
}

bool makeSymlink(const std::string &target, const std::string &path) {
  platform::FileInfo info;

  if (platform::getFileInfo(path, false, info)) {
    if (info.type == platform::FILE_DIRECTORY) {
      errno = EISDIR;
      return false;
    }

    if (!platform::removeFile(path))
      return false;
  }

  return platform::makeSymlink(target, path);
}

bool getModificationTime(const std::string &path, int64_t &time) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, true, info))
    return false;

  time = info.modificationTime;
  return true;
}

bool touchFile(const std::string &path) { return platform::touchFile(path); }

bool setMode(const std::string &path, unsigned mode) {
  return platform::setMode(path, mode);
}

std::string getRealPath(const std::string &path) {
  return platform::getRealPath(path);
}

namespace {

// The path without trailing separators, but with its root.
std::string trimSeparators(const std::string &path, size_t root) {
  std::string trimmed = path;

  while (trimmed.size() > 1 && trimmed.size() > root &&
         trimmed.back() == '/')
    trimmed.pop_back();

  return trimmed;
}

} // unnamed namespace

std::string getBaseName(const std::string &path) {
  const size_t root = platform::getRootLength(path);
  const std::string trimmed = trimSeparators(path, root);
  const size_t slash = trimmed.rfind('/');
  size_t start = slash == std::string::npos ? 0 : slash + 1;

  if (start < root)
    start = root;

  return trimmed.substr(start);
}

std::string getDirName(const std::string &path) {
  const size_t root = platform::getRootLength(path);
  const std::string trimmed = trimSeparators(path, root);

  if (trimmed.size() <= root)
    return trimmed;

  const size_t slash = trimmed.rfind('/');

  if (slash == std::string::npos)
    return ".";

  return trimmed.substr(0, slash < root ? root : slash);
}

std::string joinPath(const std::string &dir, const std::string &name) {
  if (dir.empty() || dir == ".")
    return name;

  return dir.back() == '/' ? dir + name : dir + "/" + name;
}

} // namespace util
