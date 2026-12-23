/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: MIT                                       *
 *                                                                     *
 *  Permission is hereby granted, free of charge, to any person        *
 *  obtaining a copy of this software and associated documentation     *
 *  files (the "Software"), to deal in the Software without            *
 *  restriction, including without limitation the rights to use, copy, *
 *  modify, merge, publish, distribute, sublicense, and/or sell copies *
 *  of the Software, and to permit persons to whom the Software is     *
 *  furnished to do so, subject to the following conditions:           *
 *                                                                     *
 *  The above copyright notice and this permission notice shall be     *
 *  included in all copies or substantial portions of the Software.    *
 *                                                                     *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,    *
 *  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES    *
 *  OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND           *
 *  NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT        *
 *  HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,       *
 *  WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING       *
 *  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR      *
 *  OTHER DEALINGS IN THE SOFTWARE.                                    *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_CRYPTO_BUILTIN_SHA_H
#define OSXCROSS_COMMON_CRYPTO_BUILTIN_SHA_H

// SHA-1, SHA-256, SHA-384 and SHA-512 after FIPS 180-4. Each class hashes one
// message at a time: update() any number of times, then finish(), which
// writes DigestSize bytes. reset() starts the next message.

#include <cstddef>
#include <cstdint>

namespace crypto {
namespace builtin {

// The code that compresses the blocks of SHA-1 and SHA-256: "sha-ni" if the
// CPU has the SHA extensions of x86, else "generic". The environment variable
// OSXCROSS_TOOLS_SHA=generic selects the generic C code. SHA-384 and SHA-512
// always use C.
const char *getShaImplementation();

// For the tests: true selects the generic code for SHA-1 and SHA-256, false
// the code that was chosen at the start. Not thread-safe; call it while no
// hash is running.
void useGenericSha(bool generic);

class Sha1 {
public:
  static constexpr size_t DigestSize = 20;
  static constexpr size_t BlockSize = 64;

  Sha1() { reset(); }
  void reset();
  void update(const uint8_t *data, size_t size);
  void finish(uint8_t *digest);

private:
  void compress(const uint8_t *blocks, size_t count);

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
  void compress(const uint8_t *blocks, size_t count);

  uint32_t state[8];
  uint8_t buffer[BlockSize];
  size_t bufferSize;
  uint64_t totalSize;
};

class Sha512 {
public:
  static constexpr size_t DigestSize = 64;
  static constexpr size_t BlockSize = 128;

  Sha512();
  void reset();
  void update(const uint8_t *data, size_t size);
  void finish(uint8_t *digest);

protected:
  Sha512(const uint64_t *initial, size_t digestSize);

private:
  void compress(const uint8_t *blocks, size_t count);

  void compressBlock(const uint8_t *block);

  const uint64_t *initial;
  size_t digestSize;
  uint64_t state[8];
  uint8_t buffer[BlockSize];
  size_t bufferSize;
  // Messages are far below 2^64 bytes, so the upper half of the 128-bit
  // length field is always zero.
  uint64_t totalSize;
};

// SHA-384 is SHA-512 with other initial values and a truncated result
// (FIPS 180-4, 6.5).
class Sha384 : public Sha512 {
public:
  static constexpr size_t DigestSize = 48;

  Sha384();
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_BUILTIN_SHA_H
