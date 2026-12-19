/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "bundle/changes.h"

#include <cerrno>
#include <utility>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace bundle {

void Changes::write(const std::string &path, util::Bytes data) {
  if (!dryRun)
    files.push_back({path, std::move(data), false, "", false, false});
}

void Changes::remove(const std::string &path) {
  if (!dryRun)
    files.push_back({path, {}, true, "", false, false});
}

// Stage each replacement on its destination filesystem. A private
// directory keeps the old inode and the new file out of each other's way.
bool Changes::prepare(File &file, std::string &error) {
  const std::string parent = util::getDirName(file.path);
  platform::FileInfo info;

  if (!platform::getFileInfo(parent, false, info)) {
    if (errno != ENOENT || !platform::makeDirectory(parent, 0755)) {
      error = parent + ": " + platform::getErrorMessage(errno);
      return false;
    }

    directories.push_back(parent);
  } else if (info.type != platform::FILE_DIRECTORY) {
    error = parent + ": not a directory";
    return false;
  }

  if (file.erase && !platform::getFileInfo(file.path, false, info) &&
      errno == ENOENT)
    return true;

  util::Bytes nonce(12);

  if (!platform::getRandomBytes(nonce.data(), nonce.size())) {
    error = "cannot generate a temporary file name";
    return false;
  }

  const std::string temporary =
      util::joinPath(parent, ".codesign-" + util::toHex(nonce));

  if (!platform::makeDirectory(temporary, 0700)) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  file.temporary = temporary;

  if (!file.erase && !util::writeFile(temporary + "/new", file.data)) {
    error = file.path + ": cannot write the file";
    return false;
  }

  util::Bytes().swap(file.data);
  return true;
}

bool Changes::install(File &file, std::string &error) {
  platform::FileInfo info;
  const std::string replacement = file.temporary + "/new";

  if (platform::getFileInfo(file.path, false, info)) {
    if (info.type != platform::FILE_REGULAR) {
      error = file.path + ": not a regular file";
      return false;
    }

    if ((!file.erase && !platform::setMode(replacement, info.mode)) ||
        !platform::renameFile(file.path, file.temporary + "/old")) {
      error = file.path + ": " + platform::getErrorMessage(errno);
      return false;
    }

    file.saved = true;
  } else if (errno != ENOENT) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  if (!file.erase) {
    if (!platform::renameFile(replacement, file.path)) {
      error = file.path + ": " + platform::getErrorMessage(errno);
      return false;
    }

    file.installed = true;
  }

  return true;
}

void Changes::finish(bool success, std::string &error) {
  for (auto it = files.rbegin(); it != files.rend(); ++it) {
    if (it->temporary.empty())
      continue;

    const std::string backup = it->temporary + "/old";

    if (!success && it->installed && !platform::removeFile(it->path)) {
      error += "\ncannot remove replacement: " + it->path;
      if (it->saved)
        error += "\noriginal saved at " + backup;
      continue;
    }

    if (it->saved) {
      if (success) {
        if (!platform::removeFile(backup))
          error += "\ncannot remove backup: " + backup;
      } else if (!platform::renameFile(backup, it->path)) {
        error += "\ncannot restore " + it->path + " from " + backup;
        continue;
      }
    }

    if (!it->installed && !it->erase)
      platform::removeFile(it->temporary + "/new");

    if (!platform::removeDirectory(it->temporary))
      error += "\ncannot remove temporary directory: " + it->temporary;
  }

  if (!success) {
    for (auto it = directories.rbegin(); it != directories.rend(); ++it) {
      if (!platform::removeDirectory(*it))
        error += "\ncannot remove directory: " + *it;
    }
  }
}

bool Changes::apply(std::string &error) {
  for (File &file : files) {
    if (!prepare(file, error)) {
      finish(false, error);
      return false;
    }
  }

  for (File &file : files) {
    if (!file.temporary.empty() && !install(file, error)) {
      finish(false, error);
      return false;
    }
  }

  if (!stripAttributes(attributes, error)) {
    finish(false, error);
    return false;
  }

  std::string cleanup;
  finish(true, cleanup);

  if (!cleanup.empty()) {
    error = "signature installed but cleanup failed" + cleanup;
    return false;
  }

  return true;
}

} // namespace bundle
