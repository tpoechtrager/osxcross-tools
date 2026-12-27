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
#include "common/formats/extract/output.h"

#include <cerrno>

#include "common/base/util/text.h"
#include "common/formats/extract/extractor.h"

namespace unpack {

namespace {

// The permission bits that are set; the others are never.
unsigned permissionBits(const Entry &entry, unsigned fallback) {
  return entry.hasMode ? entry.mode & 0777 : fallback;
}

} // unnamed namespace

std::string quote(const std::string &path) {
  return "'" + util::escape(path) + "'";
}

std::string systemError() { return platform::getErrorMessage(errno); }

bool collision(const std::string &path, int errorNumber, std::string &error) {
  if (errorNumber == EEXIST || errorNumber == ENOTDIR) {
    error = quote(path) +
            " collides with another entry: the same path twice, a file and "
            "a directory with one name, or names that the file system "
            "treats as the same (case, Unicode form), also with a name that "
            "was in the target before";
  } else {
    error = "cannot create " + quote(path) + ": " +
            platform::getErrorMessage(errorNumber);
  }

  return false;
}

bool OutputFile::create(platform::Directory &dir, const std::string &wanted,
                        const std::string &path, bool replace,
                        std::string &error) {
  if (replace) {
    // The old entry stays until the new file is complete.
    if (!dir.makeTempFile(writer, name)) {
      error = "cannot create a temporary file for " + quote(path) + ": " +
              systemError();
      return false;
    }
  } else {
    if (!dir.createFile(wanted, writer))
      return collision(path, errno, error);

    name = wanted;
  }

  finalName = wanted;
  replacing = replace;
  exists = true;
  return true;
}

bool OutputFile::close(const Entry &entry, std::string &error) {
  if (!platform::setFileMode(writer, permissionBits(entry, 0666),
                             !entry.exactMode)) {
    error = "cannot set the mode of " + quote(entry.path) + ": " +
            systemError();
    return false;
  }

  if (entry.hasMtime &&
      !platform::setFileModificationTime(writer, entry.mtime)) {
    error = "cannot set the time of " + quote(entry.path) + ": " +
            systemError();
    return false;
  }

  if (!writer.close()) {
    error = "cannot write " + quote(entry.path) + ": " + systemError();
    return false;
  }

  return true;
}

bool OutputFile::rename(platform::Directory &dir, const Entry &entry,
                        std::string &error) {
  if (replacing && !dir.renameEntry(name, finalName)) {
    error = "cannot replace " + quote(entry.path) + ": " + systemError();
    return false;
  }

  name = finalName;
  replacing = false;
  return true;
}

void OutputFile::remove(platform::Directory &dir, std::string *error) {
  if (!exists)
    return;

  writer.close();
  exists = false;
  replacing = false;

  if (!dir.removeFile(name) && errno != ENOENT && error != nullptr)
    *error += "; cannot remove " + quote(name) + ": " + systemError();
}

bool writeSymlink(platform::Directory &dir, const Entry &entry,
                  const std::string &name, const std::string &path,
                  bool replacing, std::string &error) {
  std::string made = name;

  if (replacing) {
    if (!dir.makeTempSymlink(entry.link, made)) {
      error = "cannot create a temporary link for " + quote(path) + ": " +
              systemError();
      return false;
    }
  } else if (!dir.makeSymlink(entry.link, name)) {
    return collision(path, errno, error);
  }

  // Not every system and file system can set the time of a link.
  if (entry.hasMtime && !dir.setSymlinkModificationTime(made, entry.mtime) &&
      errno != ENOSYS && errno != EOPNOTSUPP && errno != ENOTSUP)
    error = "cannot set the time of " + quote(path) + ": " + systemError();
  else if (replacing && !dir.renameEntry(made, name))
    error = "cannot replace " + quote(path) + ": " + systemError();
  else
    return true;

  if (!dir.removeFile(made) && errno != ENOENT)
    error += "; cannot remove " + quote(made) + ": " + systemError();

  return false;
}

bool setAttributes(platform::Directory &dir, const Entry &entry,
                   const std::string &path, std::string &error) {
  if (!dir.setMode(permissionBits(entry, 0777), !entry.exactMode)) {
    error = "cannot set the mode of " + quote(path) + ": " + systemError();
    return false;
  }

  if (entry.hasMtime && !dir.setModificationTime(entry.mtime)) {
    error = "cannot set the time of " + quote(path) + ": " + systemError();
    return false;
  }

  return true;
}

} // namespace unpack
