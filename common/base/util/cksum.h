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


#ifndef OSXCROSS_COMMON_BASE_UTIL_CKSUM_H
#define OSXCROSS_COMMON_BASE_UTIL_CKSUM_H

// The checksum of the POSIX command cksum, which is also the one in a Bom.

#include <cstddef>
#include <cstdint>

namespace util {

class PosixCksum {
public:
  PosixCksum() : crc(0), length(0) {}

  void update(const uint8_t *data, size_t size);

  // The checksum of the bytes so far, which includes their number.
  uint32_t finish() const;

private:
  uint32_t crc;
  uint64_t length;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_CKSUM_H
