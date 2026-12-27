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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "source/file-source.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"

namespace source {

namespace {

// The time as platform::FileInfo gives it, clamped to what 64 bits of
// nanoseconds hold (the years 1677 to 2262).
int64_t toNanoseconds(int64_t seconds, uint32_t nanoseconds) {
  const int64_t perSecond = 1000000000;

  if (seconds >= INT64_MAX / perSecond)
    return seconds > INT64_MAX / perSecond ||
                   nanoseconds > INT64_MAX % perSecond
               ? INT64_MAX
               : seconds * perSecond + nanoseconds;

  return seconds < INT64_MIN / perSecond ? INT64_MIN
                                         : seconds * perSecond + nanoseconds;
}

bool isUnchanged(const platform::FileReader &reader, const FileState &state) {
  platform::FileInfo info;
  return reader.getInfo(info) && info.type == platform::FILE_REGULAR &&
         info.device == state.device && info.file == state.file &&
         info.size == state.size &&
         info.modificationTime ==
             toNanoseconds(state.seconds, state.nanoseconds);
}

} // unnamed namespace

bool FileSource::read(uint64_t offset, uint8_t *buffer, size_t count,
                      std::string &error) const {
  platform::FileReader reader;

  if (path.empty() ? !reader.open(*root)
                   : !platform::openFileBelow(*root, path, reader)) {
    error = getName() + ": " + platform::getErrorMessage(errno);
    return false;
  }

  size_t got = 0;

  if (isUnchanged(reader, state)) {
    if (!reader.read(offset, buffer, count, got)) {
      error = getName() + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (got == count && isUnchanged(reader, state))
      return true;
  }

  error = getName() + ": the file changed while the image was made";
  return false;
}

std::string FileSource::getName() const {
  return path.empty() ? *root : *root + "/" + path;
}

} // namespace source
