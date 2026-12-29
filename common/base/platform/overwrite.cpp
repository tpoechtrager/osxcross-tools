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

#include "common/base/platform/platform.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

namespace platform {
namespace {

struct Rewrite {
  FileUpdater &file;
  const std::vector<uint8_t> &old;
  const std::vector<uint8_t> &data;
  size_t written; // the bytes from the start that may differ from 'old'

  bool readOld(std::vector<uint8_t> &content) {
    size_t count;
    uint8_t chunk[65536];

    do {
      if (!file.read(content.size(), chunk, sizeof(chunk), count))
        return false;

      content.insert(content.end(), chunk, chunk + count);
    } while (count == sizeof(chunk));

    return true;
  }

  bool write() {
    const size_t common = std::min(old.size(), data.size());

    // The part behind the old end first: a full disk then leaves the old
    // content untouched.
    if (data.size() > old.size() &&
        !file.write(common, data.data() + common, data.size() - common))
      return false;

    // Also counted when the write fails, as part of it may have happened.
    written = common;

    if (common && !file.write(0, data.data(), common))
      return false;

    return data.size() >= old.size() || file.resize(data.size());
  }

  // Errors are not reported; hasContent() tells whether it worked.
  void restore() {
    const size_t size = std::min(written, old.size());

    if (size)
      file.write(0, old.data(), size);

    file.resize(old.size());
  }
};

// Whether the first 'size' bytes of the file are those of 'old'; a write that
// failed may not have touched all of them.
bool hasContent(FileUpdater &file, const std::vector<uint8_t> &old) {
  std::vector<uint8_t> content(old.size() + 1);
  size_t count;
  return file.read(0, content.data(), content.size(), count) &&
         count == old.size() &&
         std::equal(old.begin(), old.end(), content.begin());
}

} // unnamed namespace

bool overwriteFile(const std::string &path, const std::vector<uint8_t> &data,
                   std::string &error) {
  FileInfo info;

  if (!getFileInfo(path, /*followLinks=*/true, info)) {
    error = std::strerror(errno);
    return false;
  }

  if (info.type != FILE_REGULAR) {
    if (writeFile(path, data))
      return true;

    error = std::strerror(errno);
    return false;
  }

  FileUpdater file;
  std::vector<uint8_t> old;
  Rewrite rewrite = {file, old, data, 0};

  if (!file.openExisting(path) || !rewrite.readOld(old)) {
    error = std::strerror(errno);
    return false;
  }

  bool ok = rewrite.write();
  int failure = errno;

  if (ok && !file.finish()) {
    ok = false;
    failure = errno;
    // The handle is gone; open the file again to write the old content back.
    rewrite.written = old.size();

    if (!file.openExisting(path)) {
      error = std::string(std::strerror(failure)) +
              "; the old content could not be restored";
      errno = failure;
      return false;
    }
  }

  if (ok)
    return true;

  rewrite.restore();
  error = std::string(std::strerror(failure)) +
          (hasContent(file, old) ? "; the old content was restored"
                                 : "; the old content could not be restored");
  errno = failure;
  return false;
}

} // namespace platform
