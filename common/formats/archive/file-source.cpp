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

#include "common/formats/archive/file-source.h"

#include <cerrno>
#include <cstring>

namespace archive {

bool FileSource::open(const std::string &path, std::string &error) {
  // The window belongs to the file that is closed by opening another one.
  windowStart = 0;
  windowSize = 0;
  windowed = false;

  if (!reader.open(path)) {
    error = path + ": " + strerror(errno);
    return false;
  }

  return true;
}

bool FileSource::setWindow(uint64_t offset, uint64_t length,
                           std::string &error) {
  if (offset > reader.getSize() || length > reader.getSize() - offset) {
    error = "the part is not inside the file";
    return false;
  }

  windowStart = offset;
  windowSize = length;
  windowed = true;
  return true;
}

bool FileSource::read(uint64_t offset, uint8_t *buffer, size_t size,
                      std::string &error) const {
  if (offset > this->size() || size > this->size() - offset) {
    error = "read beyond the end of the file";
    return false;
  }

  size_t count = 0;

  if (!reader.read(windowStart + offset, buffer, size, count)) {
    error = std::string("cannot read the file: ") + strerror(errno);
    return false;
  }

  if (count != size) {
    error = "the file is shorter than it was";
    return false;
  }

  bytesRead += size;
  return true;
}

std::function<uint64_t()> bytesReadFromNow(const FileSource &file) {
  const uint64_t before = file.getBytesRead();
  return [&file, before]() { return file.getBytesRead() - before; };
}

} // namespace archive
