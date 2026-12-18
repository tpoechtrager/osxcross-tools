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

#include "common/formats/archive/source.h"

#include <cstring>

namespace archive {

bool MemorySource::read(uint64_t offset, uint8_t *buffer, size_t size,
                        std::string &error) const {
  if (offset > length || size > length - offset) {
    error = "read beyond the end of the data";
    return false;
  }

  if (size != 0)
    memcpy(buffer, data + offset, size);

  return true;
}

SliceSource::SliceSource(const Source &base, uint64_t offset, uint64_t size)
    : base(base), start(offset), length(size),
      valid(offset <= base.size() && size <= base.size() - offset) {}

bool SliceSource::read(uint64_t offset, uint8_t *buffer, size_t size,
                       std::string &error) const {
  if (!valid) {
    error = "the part is not inside the data";
    return false;
  }

  if (offset > length || size > length - offset) {
    error = "read beyond the end of the data";
    return false;
  }

  return base.read(start + offset, buffer, size, error);
}

} // namespace archive
