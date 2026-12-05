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

#include "crypto/builtin/sha.h"

#include <cstring>

namespace crypto {
namespace builtin {

namespace {

inline uint32_t rotl32(uint32_t x, unsigned n) {
  return (x << n) | (x >> (32 - n));
}

inline uint32_t rotr32(uint32_t x, unsigned n) {
  return (x >> n) | (x << (32 - n));
}

inline uint64_t rotr64(uint64_t x, unsigned n) {
  return (x >> n) | (x << (64 - n));
}

inline uint32_t loadBE32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

inline uint64_t loadBE64(const uint8_t *p) {
  return (uint64_t(loadBE32(p)) << 32) | loadBE32(p + 4);
}

inline void storeBE32(uint8_t *p, uint32_t x) {
  p[0] = uint8_t(x >> 24);
  p[1] = uint8_t(x >> 16);
  p[2] = uint8_t(x >> 8);
  p[3] = uint8_t(x);
}

inline void storeBE64(uint8_t *p, uint64_t x) {
  storeBE32(p, uint32_t(x >> 32));
  storeBE32(p + 4, uint32_t(x));
}

// Feeds data through a block buffer. Shared by all hashes, which differ
// only in the block size and the compression function.
template <typename Hash, size_t blockSize>
void bufferedUpdate(Hash &hash, uint8_t (&buffer)[blockSize],
                    size_t &bufferSize, const uint8_t *data, size_t size,
                    void (Hash::*compress)(const uint8_t *)) {
  if (bufferSize) {
    size_t n = blockSize - bufferSize;

    if (n > size)
      n = size;

    std::memcpy(buffer + bufferSize, data, n);
    bufferSize += n;
    data += n;
    size -= n;

    if (bufferSize < blockSize)
      return;

    (hash.*compress)(buffer);
    bufferSize = 0;
  }

  for (; size >= blockSize; data += blockSize, size -= blockSize)
    (hash.*compress)(data);

  if (size) {
    std::memcpy(buffer, data, size);
    bufferSize = size;
  }
}

// The constants of FIPS 180-4, 4.2.2: the first 32 bits of the fractional
// parts of the cube roots of the first 64 primes.
const uint32_t Sha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

// FIPS 180-4, 4.2.3: the first 64 bits of the fractional parts of the cube
// roots of the first 80 primes.
const uint64_t Sha384K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL,
    0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL,
    0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL,
    0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL,
    0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL,
    0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL,
    0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL,
    0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL,
    0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL,
    0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL,
    0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL,
    0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL,
    0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL,
    0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL,
    0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL,
    0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL,
    0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

// FIPS 180-4, 5.3.3: the first 32 bits of the fractional parts of the square
// roots of the first eight primes.
const uint32_t Sha256Initial[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};

// FIPS 180-4, 5.3.4: the first 64 bits of the fractional parts of the square
// roots of the ninth through sixteenth primes.
const uint64_t Sha384Initial[8] = {
    0xcbbb9d5dc1059ed8ULL, 0x629a292a367cd507ULL,
    0x9159015a3070dd17ULL, 0x152fecd8f70e5939ULL,
    0x67332667ffc00b31ULL, 0x8eb44a8768581511ULL,
    0xdb0c2e0d64f98fa7ULL, 0x47b5481dbefa4fa4ULL,
};

// Appends the padding of FIPS 180-4, 5.1: a 1 bit, zeros, and the message
// length in bits in the last lengthSize bytes of the final block.
template <typename Hash, size_t blockSize>
void pad(Hash &hash, uint8_t (&buffer)[blockSize], size_t &bufferSize,
         uint64_t totalSize, size_t lengthSize,
         void (Hash::*compress)(const uint8_t *)) {
  buffer[bufferSize++] = 0x80;

  if (bufferSize > blockSize - lengthSize) {
    std::memset(buffer + bufferSize, 0, blockSize - bufferSize);
    (hash.*compress)(buffer);
    bufferSize = 0;
  }

  std::memset(buffer + bufferSize, 0, blockSize - 8 - bufferSize);
  storeBE64(buffer + blockSize - 8, totalSize << 3);
  (hash.*compress)(buffer);
  bufferSize = 0;
}

} // unnamed namespace

constexpr size_t Sha1::DigestSize;
constexpr size_t Sha1::BlockSize;
constexpr size_t Sha256::DigestSize;
constexpr size_t Sha256::BlockSize;
constexpr size_t Sha384::DigestSize;
constexpr size_t Sha384::BlockSize;

//
// SHA-1 (FIPS 180-4, 6.1)
//

void Sha1::reset() {
  state[0] = 0x67452301;
  state[1] = 0xefcdab89;
  state[2] = 0x98badcfe;
  state[3] = 0x10325476;
  state[4] = 0xc3d2e1f0;
  bufferSize = 0;
  totalSize = 0;
}

void Sha1::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha1::compress);
}

void Sha1::finish(uint8_t *digest) {
  pad(*this, buffer, bufferSize, totalSize, 8, &Sha1::compress);

  for (int i = 0; i < 5; ++i)
    storeBE32(digest + 4 * i, state[i]);
}

void Sha1::compress(const uint8_t *block) {
  uint32_t w[80];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE32(block + 4 * t);

  for (int t = 16; t < 80; ++t)
    w[t] = rotl32(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);

  uint32_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4];

  for (int t = 0; t < 80; ++t) {
    uint32_t f, k;

    if (t < 20) {
      f = (b & c) | (~b & d);
      k = 0x5a827999;
    } else if (t < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1;
    } else if (t < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdc;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6;
    }

    uint32_t temp = rotl32(a, 5) + f + e + k + w[t];
    e = d;
    d = c;
    c = rotl32(b, 30);
    b = a;
    a = temp;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
}

//
// SHA-256 (FIPS 180-4, 6.2)
//

void Sha256::reset() {
  std::memcpy(state, Sha256Initial, sizeof(state));
  bufferSize = 0;
  totalSize = 0;
}

void Sha256::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha256::compress);
}

void Sha256::finish(uint8_t *digest) {
  pad(*this, buffer, bufferSize, totalSize, 8, &Sha256::compress);

  for (int i = 0; i < 8; ++i)
    storeBE32(digest + 4 * i, state[i]);
}

void Sha256::compress(const uint8_t *block) {
  uint32_t w[64];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE32(block + 4 * t);

  for (int t = 16; t < 64; ++t) {
    uint32_t s0 = rotr32(w[t - 15], 7) ^ rotr32(w[t - 15], 18) ^
                  (w[t - 15] >> 3);
    uint32_t s1 = rotr32(w[t - 2], 17) ^ rotr32(w[t - 2], 19) ^
                  (w[t - 2] >> 10);
    w[t] = s1 + w[t - 7] + s0 + w[t - 16];
  }

  uint32_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4], f = state[5], g = state[6], h = state[7];

  for (int t = 0; t < 64; ++t) {
    uint32_t sum1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = h + sum1 + ch + Sha256K[t] + w[t];
    uint32_t sum0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = sum0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

//
// SHA-384 (FIPS 180-4, 6.4 and 6.5)
//

void Sha384::reset() {
  std::memcpy(state, Sha384Initial, sizeof(state));
  bufferSize = 0;
  totalSize = 0;
}

void Sha384::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha384::compress);
}

void Sha384::finish(uint8_t *digest) {
  // The length field has 16 bytes; its upper 8 stay zero.
  pad(*this, buffer, bufferSize, totalSize, 16, &Sha384::compress);

  for (int i = 0; i < 6; ++i)
    storeBE64(digest + 8 * i, state[i]);
}

void Sha384::compress(const uint8_t *block) {
  uint64_t w[80];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE64(block + 8 * t);

  for (int t = 16; t < 80; ++t) {
    uint64_t s0 = rotr64(w[t - 15], 1) ^ rotr64(w[t - 15], 8) ^
                  (w[t - 15] >> 7);
    uint64_t s1 = rotr64(w[t - 2], 19) ^ rotr64(w[t - 2], 61) ^
                  (w[t - 2] >> 6);
    w[t] = s1 + w[t - 7] + s0 + w[t - 16];
  }

  uint64_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4], f = state[5], g = state[6], h = state[7];

  for (int t = 0; t < 80; ++t) {
    uint64_t sum1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
    uint64_t ch = (e & f) ^ (~e & g);
    uint64_t t1 = h + sum1 + ch + Sha384K[t] + w[t];
    uint64_t sum0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
    uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint64_t t2 = sum0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

} // namespace builtin
} // namespace crypto
