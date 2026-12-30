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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/collected-file.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/civil-time.h"

namespace diskimage {

namespace {

bool isUnchanged(const platform::FileReader &reader, const FileState &state) {
  // FileInfo has the time clamped like getNanosecondTime() does it.
  platform::FileInfo info;
  return reader.getInfo(info) && info.type == platform::FILE_REGULAR &&
         info.device == state.device && info.file == state.file &&
         info.size == state.size &&
         info.modificationTime ==
             util::getNanosecondTime(state.seconds, state.nanoseconds);
}

} // unnamed namespace

bool CollectedFile::read(uint64_t offset, uint8_t *buffer, size_t count,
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

std::string CollectedFile::getName() const {
  return path.empty() ? *root : *root + "/" + path;
}

} // namespace diskimage
