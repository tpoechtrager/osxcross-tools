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


#include "common/crypto/md5.h"

#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"

namespace crypto {
namespace {

// The shift amounts of the 64 steps, four per round.
const uint32_t Shifts[4][4] = {
    {7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};

// floor(abs(sin(i + 1)) * 2^32)
const uint32_t Constants[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a,
    0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
    0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
    0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
    0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
    0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
    0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
    0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
    0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};

uint32_t rotateLeft(uint32_t value, uint32_t count) {
  return value << count | value >> (32 - count);
}

void processBlock(const uint8_t *block, uint32_t state[4]) {
  uint32_t words[16];

  for (int i = 0; i < 16; ++i)
    words[i] = util::readLE32(block + 4 * i);

  uint32_t a = state[0];
  uint32_t b = state[1];
  uint32_t c = state[2];
  uint32_t d = state[3];

  for (uint32_t i = 0; i < 64; ++i) {
    uint32_t f;
    uint32_t g;

    if (i < 16) {
      f = (b & c) | (~b & d);
      g = i;
    } else if (i < 32) {
      f = (d & b) | (~d & c);
      g = (5 * i + 1) % 16;
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (3 * i + 5) % 16;
    } else {
      f = c ^ (b | ~d);
      g = (7 * i) % 16;
    }

    const uint32_t next = d;
    d = c;
    c = b;
    b += rotateLeft(a + f + Constants[i] + words[g], Shifts[i / 16][i % 4]);
    a = next;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
}

} // unnamed namespace

std::string md5(const std::string &data) {
  uint32_t state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};

  // The data, a 0x80 byte, zeros up to 56 bytes in the last block, and the
  // length in bits as a little-endian 64-bit number.
  std::string padded = data;
  padded += '\x80';

  while (padded.size() % 64 != 56)
    padded += '\0';

  uint8_t length[8];
  util::writeLE64(length, static_cast<uint64_t>(data.size()) * 8);
  padded.append(reinterpret_cast<const char *>(length), 8);

  for (size_t i = 0; i < padded.size(); i += 64)
    processBlock(reinterpret_cast<const uint8_t *>(padded.data()) + i, state);

  std::string digest;

  for (uint32_t word : state) {
    uint8_t bytes[4];
    util::writeLE32(bytes, word);
    digest.append(reinterpret_cast<const char *>(bytes), 4);
  }

  return digest;
}

} // namespace crypto
