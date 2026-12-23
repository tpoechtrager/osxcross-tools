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

#include <algorithm>
#include <cerrno>
#include <utility>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace bundle {

namespace {

const char TemporaryPrefix[] = ".codesign-";
constexpr size_t NonceSize = 12;

} // unnamed namespace

bool Changes::isTemporary(const std::string &path, std::string &error) {
  const size_t prefix = sizeof(TemporaryPrefix) - 1;
  const size_t length = prefix + 2 * NonceSize;
  size_t start = 0;

  while (start < path.size()) {
    const size_t end = std::min(path.find('/', start), path.size());
    const std::string name = path.substr(start, end - start);

    if (name.size() == length &&
        name.compare(0, prefix, TemporaryPrefix) == 0 &&
        name.find_first_not_of("0123456789abcdef", prefix) ==
            std::string::npos) {
      error = path.substr(0, end) +
              ": left by a codesign that was killed; delete it, or move its "
              "file \"old\" back if the original is missing";
      return true;
    }

    start = end + 1;
  }

  return false;
}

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

  if (onStep && !onStep(file.path)) {
    error = file.path + ": stopped";
    return false;
  }

  if (!platform::getFileInfo(parent, false, info)) {
    if (errno == ENOENT && file.erase)
      return true;

    if (errno != ENOENT || !platform::makeDirectory(parent, 0755)) {
      error = parent + ": " + platform::getErrorMessage(errno);
      return false;
    }

    directories.push_back(parent);
  } else if (info.type != platform::FILE_DIRECTORY) {
    error = parent + ": not a directory";
    return false;
  }

  const bool exists = platform::getFileInfo(file.path, false, info);

  if (!exists && errno != ENOENT) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  if (!exists && file.erase)
    return true;

  if (exists && info.type != platform::FILE_REGULAR) {
    error = file.path + ": not a regular file";
    return false;
  }

  util::Bytes nonce(NonceSize);

  if (!platform::getRandomBytes(nonce.data(), nonce.size())) {
    error = "cannot generate a temporary file name";
    return false;
  }

  const std::string temporary =
      util::joinPath(parent, TemporaryPrefix + util::toHex(nonce));

  if (!platform::makeDirectory(temporary, 0700)) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  file.temporary = temporary;

  if (file.erase)
    return true;

  if (!platform::createReplacement(exists ? file.path : std::string(),
                                   temporary + "/new", file.data)) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  util::Bytes().swap(file.data);

  // The old file keeps its name until the new one takes it. Without hard links,
  // a copy does as well.
  if (exists && !platform::makeHardLink(file.path, temporary + "/old")) {
    util::Bytes old;

    if (!util::readRegularFile(file.path, old) ||
        !platform::createReplacement(file.path, temporary + "/old", old)) {
      error = file.path + ": " + platform::getErrorMessage(errno);
      return false;
    }
  }

  file.saved = exists;
  return true;
}

bool Changes::install(File &file, std::string &error) {
  if (onStep && !onStep(file.path)) {
    error = file.path + ": stopped";
    return false;
  }

  if (!(file.erase
            ? platform::renameFile(file.path, file.temporary + "/old")
            : platform::renameFileOver(file.temporary + "/new", file.path))) {
    error = file.path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  file.saved |= file.erase;
  file.installed = true;
  return true;
}

void Changes::finish(bool success, std::string &error) {
  for (auto it = files.rbegin(); it != files.rend(); ++it) {
    if (it->temporary.empty())
      continue;

    const std::string backup = it->temporary + "/old";

    if (!success && it->installed) {
      if (it->saved ? !platform::renameFileOver(backup, it->path)
                    : !platform::removeFile(it->path)) {
        error += it->saved ? "\ncannot restore " + it->path + " from " + backup
                           : "\ncannot remove replacement: " + it->path;
        continue;
      }
    } else if (it->saved && !platform::removeFile(backup)) {
      error += "\ncannot remove backup: " + backup;
    }

    if (!it->installed) {
      platform::removeFile(it->temporary + "/new");
      // A copy that was not completed.
      platform::removeFile(backup);
    }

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
  const platform::SignalBlock block;

  for (File &file : files) {
    bool ok = prepare(file, error);

    if (ok && block.isPending()) {
      error = "interrupted";
      ok = false;
    }

    if (!ok) {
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
