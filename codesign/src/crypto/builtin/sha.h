/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_CRYPTO_BUILTIN_SHA_H
#define OSXCROSS_CODESIGN_CRYPTO_BUILTIN_SHA_H

// SHA-1, SHA-256 and SHA-384 after FIPS 180-4. Each class hashes one
// message at a time: update() any number of times, then finish(), which
// writes DigestSize bytes. reset() starts the next message.

#include <cstddef>
#include <cstdint>

namespace crypto {
namespace builtin {

class Sha1 {
public:
  static constexpr size_t DigestSize = 20;
  static constexpr size_t BlockSize = 64;

  Sha1() { reset(); }
  void reset();
  void update(const uint8_t *data, size_t size);
  void finish(uint8_t *digest);

private:
  void compress(const uint8_t *block);

  uint32_t state[5];
  uint8_t buffer[BlockSize];
  size_t bufferSize;
  uint64_t totalSize;
};

class Sha256 {
public:
  static constexpr size_t DigestSize = 32;
  static constexpr size_t BlockSize = 64;

  Sha256() { reset(); }
  void reset();
  void update(const uint8_t *data, size_t size);
  void finish(uint8_t *digest);

private:
  void compress(const uint8_t *block);

  uint32_t state[8];
  uint8_t buffer[BlockSize];
  size_t bufferSize;
  uint64_t totalSize;
};

// SHA-384 is SHA-512 with other initial values and a truncated result
// (FIPS 180-4, 6.5).
class Sha384 {
public:
  static constexpr size_t DigestSize = 48;
  static constexpr size_t BlockSize = 128;

  Sha384() { reset(); }
  void reset();
  void update(const uint8_t *data, size_t size);
  void finish(uint8_t *digest);

private:
  void compress(const uint8_t *block);

  uint64_t state[8];
  uint8_t buffer[BlockSize];
  size_t bufferSize;
  // Messages are far below 2^64 bytes, so the upper half of the 128-bit
  // length field is always zero.
  uint64_t totalSize;
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_CODESIGN_CRYPTO_BUILTIN_SHA_H
