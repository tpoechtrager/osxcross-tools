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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "copy/file-source.h"

#include <cerrno>

namespace copy {

bool FileSource::read(uint64_t offset, uint8_t *buffer, size_t size,
                      std::string &error) const {
  size_t count = 0;
  platform::FileInfo info;

  if (!reader.read(offset, buffer, size, count) || !reader.getInfo(info)) {
    error = platform::getErrorMessage(errno);
    return false;
  }

  if (count != size || info.size < end || (!follow && info.size != end)) {
    error = "the file changed while it was read";
    return false;
  }

  if (follow && offset + size == end && info.size > end &&
      rounds < MaxRounds) {
    end = info.size;
    rounds++;
  }

  return true;
}

} // namespace copy
