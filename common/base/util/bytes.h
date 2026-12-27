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

#ifndef OSXCROSS_COMMON_BASE_UTIL_BYTES_H
#define OSXCROSS_COMMON_BASE_UTIL_BYTES_H

// Byte buffers, integers of a fixed byte order, and hexadecimal text.
// Apple's code signature formats are big-endian, Mach-O on all of Apple's
// current platforms little-endian.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace util {

typedef std::vector<uint8_t> Bytes;

inline uint16_t readBE16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

inline uint32_t readBE32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
         static_cast<uint32_t>(p[2]) << 8 | p[3];
}

inline uint64_t readBE64(const uint8_t *p) {
  return static_cast<uint64_t>(readBE32(p)) << 32 | readBE32(p + 4);
}

inline uint16_t readLE16(const uint8_t *p) {
  return static_cast<uint16_t>(p[1] << 8 | p[0]);
}

inline uint32_t readLE32(const uint8_t *p) {
  return static_cast<uint32_t>(p[3]) << 24 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[1]) << 8 | p[0];
}

inline uint64_t readLE64(const uint8_t *p) {
  return static_cast<uint64_t>(readLE32(p + 4)) << 32 | readLE32(p);
}

inline void writeBE16(uint8_t *p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value >> 8);
  p[1] = static_cast<uint8_t>(value);
}

inline void writeBE32(uint8_t *p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value >> 24);
  p[1] = static_cast<uint8_t>(value >> 16);
  p[2] = static_cast<uint8_t>(value >> 8);
  p[3] = static_cast<uint8_t>(value);
}

inline void writeBE64(uint8_t *p, uint64_t value) {
  writeBE32(p, static_cast<uint32_t>(value >> 32));
  writeBE32(p + 4, static_cast<uint32_t>(value));
}

inline void writeLE16(uint8_t *p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
}

inline void writeLE32(uint8_t *p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
  p[2] = static_cast<uint8_t>(value >> 16);
  p[3] = static_cast<uint8_t>(value >> 24);
}

inline void writeLE64(uint8_t *p, uint64_t value) {
  writeLE32(p, static_cast<uint32_t>(value));
  writeLE32(p + 4, static_cast<uint32_t>(value >> 32));
}

void appendBE16(Bytes &bytes, uint16_t value);
void appendBE32(Bytes &bytes, uint32_t value);
void appendBE64(Bytes &bytes, uint64_t value);
void append(Bytes &bytes, const Bytes &other);
void append(Bytes &bytes, const std::string &text);

Bytes toBytes(const std::string &text);
std::string toString(const Bytes &bytes);

// Lower case hexadecimal digits, two per byte.
std::string toHex(const uint8_t *data, size_t size);
std::string toHex(const Bytes &bytes);

// Accepts upper and lower case digits; fails for an odd number of digits or
// any other character.
bool fromHex(const std::string &text, Bytes &bytes);

// Rounds up to a multiple of 'alignment', which is a power of two.
inline uint64_t alignUp(uint64_t value, uint64_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_BYTES_H
