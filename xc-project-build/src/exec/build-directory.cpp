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


#include "exec/build-directory.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exec {
namespace {

const char *const MarkName = ".xc-project-build-directory";
const char *const MarkText =
    "Created by xc-project-build, which deletes this directory with clean.\n";
const char *const XcodeAttribute = "com.apple.xcode.CreatedByBuildSystem";

std::string getIdentity(const platform::FileInfo &info) {
  return std::to_string(info.device) + " " + std::to_string(info.file);
}

} // unnamed namespace

std::vector<std::string> getBuildDirectories(const settings::Table &table) {
  std::vector<std::string> dirs = {table.get("SYMROOT")};
  const std::string objRoot = table.get("OBJROOT");

  for (const char *name : {"CONFIGURATION_BUILD_DIR", "TARGET_BUILD_DIR"}) {
    // With DEPLOYMENT_LOCATION it is in DSTROOT or OBJROOT. DSTROOT is not
    // ours: it gets no mark, and clean leaves it.
    if (std::string(name) == "TARGET_BUILD_DIR" &&
        table.isYes("DEPLOYMENT_LOCATION"))
      continue;

    const std::string dir = table.get(name);

    if (!util::startsWith(dir + "/", dirs[0] + "/") &&
        !util::startsWith(dir + "/", objRoot + "/") && dir != dirs.back())
      dirs.push_back(dir);
  }

  if (objRoot != dirs[0])
    dirs.push_back(objRoot);

  return dirs;
}

bool makeBuildDirectory(const std::string &path, std::string &error) {
  if (path.empty())
    return true;

  platform::FileInfo info;

  if (util::pathExists(path)) {
    // Also through a link.
    if (platform::getFileInfo(path, /*followLinks=*/true, info)) {
      if (info.type == platform::FILE_DIRECTORY)
        return true;

      error = "unable to create '" + path + "': it is not a directory";
      return false;
    }

    std::string target;
    error = "unable to create '" + path + "': ";

    if (util::readLink(path, target))
      error += "it is a symbolic link to '" + target +
               "', which does not exist";
    else
      error += platform::getErrorMessage(errno);

    return false;
  }

  if (util::makeDirectories(util::getDirName(path))) {
    if (platform::makeDirectory(path, 0755)) {
      const std::string mark = util::joinPath(path, MarkName);

      if (platform::getFileInfo(path, /*followLinks=*/false, info) &&
          util::writeFile(mark,
                          util::toBytes(MarkText + getIdentity(info) + "\n" +
                                        util::getRealPath(path) + "\n")))
        return true;

      // Without the mark, every later clean would refuse the directory.
      const int saved = errno;
      platform::removeFile(mark);
      platform::removeDirectory(path);
      errno = saved;
    } else if (errno == EEXIST) {
      return true;
    }
  }

  error = "unable to create '" + path +
          "': " + platform::getErrorMessage(errno);
  return false;
}

bool isMarkedBuildDirectory(const std::string &path) {
  std::string dir = path;

  // With a slash at the end, a link would be followed.
  while (dir.size() > 1 && dir[dir.size() - 1] == '/')
    dir.erase(dir.size() - 1);

  platform::FileInfo info;

  if (!platform::getFileInfo(dir, /*followLinks=*/false, info) ||
      info.type != platform::FILE_DIRECTORY)
    return false;

  util::Bytes data;

  if (platform::isMacOS() &&
      platform::getAttribute(dir, XcodeAttribute, data) &&
      util::toString(data) == "true")
    return true;

  if (!util::readRegularFile(util::joinPath(dir, MarkName), data))
    return false;

  const std::string text = util::toString(data);
  const size_t start = std::string(MarkText).size();
  const size_t end = text.find('\n', start);

  return util::startsWith(text, MarkText) && end != std::string::npos &&
         (text.substr(start, end - start) == getIdentity(info) ||
          text.substr(end + 1) == util::getRealPath(dir) + "\n");
}

bool removeBuildTree(const std::string &path) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, /*followLinks=*/false, info))
    return errno == ENOENT;

  if (info.type != platform::FILE_DIRECTORY)
    return platform::removeFile(path);

  std::vector<std::string> names;

  if (!util::listDirectory(path, names))
    return false;

  bool marked = false;

  for (const std::string &name : names) {
    const std::string entry = util::joinPath(path, name);

    if (name == MarkName && !util::isDirectory(entry))
      marked = true;
    else if (!removeBuildTree(entry))
      return false;
  }

  if (!marked)
    return platform::removeDirectory(path);

  // Without the mark, clean would refuse the directory next time. A signal
  // must not come between the two calls, and if the directory stays, so
  // does the mark.
  const platform::SignalBlock block;
  const std::string mark = util::joinPath(path, MarkName);
  util::Bytes data;
  const bool haveData = util::readRegularFile(mark, data);

  if (!platform::removeFile(mark))
    return false;

  if (platform::removeDirectory(path))
    return true;

  const int error = errno;

  if (haveData)
    util::writeFile(mark, data);

  errno = error;
  return false;
}

bool BuildLock::lock(const std::string &objRoot, std::string &error) {
  std::unique_ptr<platform::DirectoryLock> lock(new platform::DirectoryLock);
  platform::FileInfo info;

  if (objRoot.empty() || holds(objRoot))
    return true;

  if (!lock->lock(objRoot)) {
    if (errno == ENOENT)
      return true;

    if (errno == EWOULDBLOCK) {
      error = "the build directory '" + objRoot +
              "' is locked: another build or clean is running in it";
      return false;
    }
  }

  if (platform::getFileInfo(objRoot, /*followLinks=*/true, info)) {
    locked.insert(std::make_pair(info.device, info.file));
    locks.push_back(std::move(lock));
  }

  return true;
}

bool BuildLock::holds(const std::string &objRoot) const {
  platform::FileInfo info;
  return platform::getFileInfo(objRoot, /*followLinks=*/true, info) &&
         locked.count(std::make_pair(info.device, info.file));
}

} // namespace exec
