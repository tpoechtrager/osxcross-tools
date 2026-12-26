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


#include "common/base/util/cksum.h"

namespace util {

namespace {

// The table of the polynomial 0x04C11DB7, most significant bit first.
struct Table {
  Table() {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t value = i << 24;

      for (int bit = 0; bit < 8; ++bit)
        value = (value << 1) ^ (value & 0x80000000u ? 0x04c11db7u : 0);

      entries[i] = value;
    }
  }

  uint32_t entries[256];
};

uint32_t addByte(uint32_t crc, uint8_t byte) {
  static const Table Entries;
  return (crc << 8) ^ Entries.entries[(crc >> 24) ^ byte];
}

} // unnamed namespace

void PosixCksum::update(const uint8_t *data, size_t size) {
  for (size_t i = 0; i < size; ++i)
    crc = addByte(crc, data[i]);

  length += size;
}

uint32_t PosixCksum::finish() const {
  uint32_t result = crc;

  // The number of bytes follows them, the least significant first.
  for (uint64_t rest = length; rest != 0; rest >>= 8)
    result = addByte(result, static_cast<uint8_t>(rest));

  return ~result;
}

} // namespace util
