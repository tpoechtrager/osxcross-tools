/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

/* Emulation of the instructions of AES, PMULL, SHA1, SHA256, SHA512 and CRC32,
 * after the pseudocode of the Arm Architecture Reference Manual and FIPS 180-4
 * and 197. See emulate-aarch64.h.
 *
 * The tables are constant, so that a signal handler can use them. Unlike the
 * instructions, AES takes a time that depends on the data: the lookups go
 * through the cache. */
#include "emulate-aarch64.h"

/* The S-box of FIPS 197 and its inverse. */
// clang-format off
static const uint8_t sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5,
    0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0,
    0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc,
    0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a,
    0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0,
    0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b,
    0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85,
    0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5,
    0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17,
    0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88,
    0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c,
    0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9,
    0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6,
    0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e,
    0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94,
    0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68,
    0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
};
// clang-format on

// clang-format off
static const uint8_t inverse_sbox[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38,
    0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87,
    0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d,
    0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2,
    0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16,
    0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda,
    0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a,
    0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02,
    0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea,
    0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85,
    0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89,
    0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20,
    0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31,
    0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d,
    0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0,
    0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26,
    0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d,
};
// clang-format on

static unsigned byte_of(const uint64_t *v, unsigned i) {
  return (unsigned)(v[i / 8] >> i % 8 * 8) & 0xff;
}

static uint32_t word_of(const uint64_t *v, unsigned i) {
  return (uint32_t)(v[i / 2] >> i % 2 * 32);
}

static uint64_t pair(uint32_t low, uint32_t high) {
  return low | (uint64_t)high << 32;
}

static uint32_t rotate_right32(uint32_t value, unsigned n) {
  return value >> n | value << (32 - n);
}

static uint64_t rotate_right64(uint64_t value, unsigned n) {
  return value >> n | value << (64 - n);
}

/* Multiplication by x in the field of AES, without a branch. */
static unsigned times_x(unsigned a) {
  return (a << 1 ^ (a >> 7) * 0x1b) & 0xff;
}

static uint32_t mix_column(uint32_t column, int inverse) {
  unsigned a[4], b[4];
  uint32_t result = 0;

  for (int i = 0; i < 4; i++)
    a[i] = column >> i * 8 & 0xff;

  if (inverse) { /* InvMixColumns is MixColumns after this step */
    unsigned u = times_x(times_x(a[0] ^ a[2])),
             v = times_x(times_x(a[1] ^ a[3]));

    a[0] ^= u, a[2] ^= u;
    a[1] ^= v, a[3] ^= v;
  }

  for (int i = 0; i < 4; i++) {
    b[i] = times_x(a[i] ^ a[(i + 1) % 4]) ^ a[(i + 1) % 4] ^ a[(i + 2) % 4] ^
           a[(i + 3) % 4];
    result |= (uint32_t)b[i] << i * 8;
  }

  return result;
}

/* aese and aesd add the round key and then substitute and shift. aesmc and
 * aesimc mix the columns. */
static void aes(uint32_t insn, struct mrun_state *s) {
  uint64_t *d = s->v[RD(insn)];
  const uint64_t *n = s->v[RN(insn)];
  unsigned opcode = insn >> 12 & 3; /* aese, aesd, aesmc, aesimc */
  uint64_t result[2] = {0, 0};

  if (opcode < 2) {
    uint64_t state[2] = {d[0] ^ n[0], d[1] ^ n[1]};

    for (unsigned column = 0; column < 4; column++)
      for (unsigned row = 0; row < 4; row++) {
        /* ShiftRows moves row R to the left by R columns, its inverse to the
         * right. */
        unsigned from = (column + (opcode ? 4 - row : row)) % 4;
        unsigned value = byte_of(state, from * 4 + row);
        unsigned i = column * 4 + row;

        result[i / 8] |= (uint64_t)(opcode ? inverse_sbox[value] : sbox[value])
                         << i % 8 * 8;
      }
  } else {
    for (unsigned i = 0; i < 2; i++)
      result[i] = pair(mix_column(word_of(n, 2 * i), opcode == 3),
                       mix_column(word_of(n, 2 * i + 1), opcode == 3));
  }

  d[0] = result[0];
  d[1] = result[1];
}

/* pmull and pmull2 of two doublewords: the product without carries. */
static void polynomial_multiply(uint32_t insn, struct mrun_state *s) {
  unsigned upper = insn >> 30 & 1;
  uint64_t a = s->v[RN(insn)][upper], b = s->v[RM(insn)][upper], low = 0,
           high = 0;

  for (unsigned i = 0; i < 64; i++) {
    uint64_t mask = -(b >> i & 1);

    low ^= (a << i) & mask;
    high ^= i ? (a >> (64 - i)) & mask : 0;
  }

  s->v[RD(insn)][0] = low;
  s->v[RD(insn)][1] = high;
}

/* SHA1 and SHA256: the functions of FIPS 180-4. */
static uint32_t choose(uint32_t x, uint32_t y, uint32_t z) {
  return ((y ^ z) & x) ^ z;
}

static uint32_t majority(uint32_t x, uint32_t y, uint32_t z) {
  return (x & y) | ((x | y) & z);
}

static void sha1(uint32_t insn, struct mrun_state *s) {
  uint64_t *d = s->v[RD(insn)];
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)];
  uint32_t result[4];

  if (insn >> 21 & 1) { /* two registers: sha1h, sha1su1 */
    if (!(insn >> 12 & 1)) {
      result[0] = rotate_right32(word_of(n, 0), 2);
      result[1] = result[2] = result[3] = 0;
    } else {
      for (int i = 0; i < 4; i++) {
        uint32_t t = word_of(d, i) ^ (i < 3 ? word_of(n, i + 1) : 0);

        result[i] = rotate_right32(t, 31);
      }
      result[3] ^= rotate_right32(word_of(d, 0) ^ word_of(n, 1), 30);
    }
  } else if ((insn >> 12 & 7) == 3) { /* sha1su0 */
    for (int i = 0; i < 4; i++)
      result[i] = (i < 2 ? word_of(d, i + 2) : word_of(n, i - 2)) ^
                  word_of(d, i) ^ word_of(m, i);
  } else { /* sha1c, sha1p, sha1m: four rounds */
    uint32_t x[4], y = word_of(n, 0);

    for (int i = 0; i < 4; i++)
      x[i] = word_of(d, i);
    for (int round = 0; round < 4; round++) {
      unsigned f = insn >> 12 & 3;
      uint32_t t = f == 0   ? choose(x[1], x[2], x[3])
                   : f == 1 ? x[1] ^ x[2] ^ x[3]
                            : majority(x[1], x[2], x[3]);

      y += rotate_right32(x[0], 27) + t + word_of(m, round);

      /* <y, x> rotates to the left by one word */
      uint32_t top = x[3];

      x[3] = x[2];
      x[2] = rotate_right32(x[1], 2);
      x[1] = x[0];
      x[0] = y;
      y = top;
    }
    for (int i = 0; i < 4; i++)
      result[i] = x[i];
  }

  d[0] = pair(result[0], result[1]);
  d[1] = pair(result[2], result[3]);
}

static uint32_t sha256_schedule0(uint32_t x) {
  return rotate_right32(x, 7) ^ rotate_right32(x, 18) ^ x >> 3;
}

static uint32_t sha256_schedule1(uint32_t x) {
  return rotate_right32(x, 17) ^ rotate_right32(x, 19) ^ x >> 10;
}

static void sha256(uint32_t insn, struct mrun_state *s) {
  uint64_t *d = s->v[RD(insn)];
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)];
  uint32_t result[4];

  if (insn >> 21 & 1) { /* sha256su0 */
    for (int i = 0; i < 4; i++)
      result[i] = word_of(d, i) +
                  sha256_schedule0(i < 3 ? word_of(d, i + 1) : word_of(n, 0));
  } else if ((insn >> 12 & 7) == 6) { /* sha256su1 */
    for (int i = 0; i < 4; i++) {
      uint32_t previous = i < 2 ? word_of(m, i + 2) : result[i - 2];

      result[i] = sha256_schedule1(previous) + word_of(d, i) +
                  (i < 3 ? word_of(n, i + 1) : word_of(m, 0));
    }
  } else { /* sha256h and sha256h2: four rounds, x is abcd and y is efgh */
    int second = insn >> 12 & 1;
    uint32_t x[4], y[4];

    for (int i = 0; i < 4; i++) {
      x[i] = word_of(second ? n : d, i);
      y[i] = word_of(second ? d : n, i);
    }
    for (int round = 0; round < 4; round++) {
      uint32_t sum1 = rotate_right32(y[0], 6) ^ rotate_right32(y[0], 11) ^
                      rotate_right32(y[0], 25);
      uint32_t sum0 = rotate_right32(x[0], 2) ^ rotate_right32(x[0], 13) ^
                      rotate_right32(x[0], 22);
      uint32_t t = y[3] + sum1 + choose(y[0], y[1], y[2]) + word_of(m, round);
      uint32_t e = t + x[3], a = t + sum0 + majority(x[0], x[1], x[2]);

      for (int i = 3; i > 0; i--) {
        x[i] = x[i - 1];
        y[i] = y[i - 1];
      }
      x[0] = a;
      y[0] = e;
    }
    for (int i = 0; i < 4; i++)
      result[i] = second ? y[i] : x[i];
  }

  d[0] = pair(result[0], result[1]);
  d[1] = pair(result[2], result[3]);
}

static uint64_t sha512_sum0(uint64_t x) {
  return rotate_right64(x, 28) ^ rotate_right64(x, 34) ^ rotate_right64(x, 39);
}

static uint64_t sha512_sum1(uint64_t x) {
  return rotate_right64(x, 14) ^ rotate_right64(x, 18) ^ rotate_right64(x, 41);
}

static uint64_t sha512_schedule0(uint64_t x) {
  return rotate_right64(x, 1) ^ rotate_right64(x, 8) ^ x >> 7;
}

static uint64_t sha512_schedule1(uint64_t x) {
  return rotate_right64(x, 19) ^ rotate_right64(x, 61) ^ x >> 6;
}

static void sha512(uint32_t insn, struct mrun_state *s) {
  uint64_t *d = s->v[RD(insn)];
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)];
  uint64_t result[2];

  if (insn >> 23 & 1) { /* sha512su0 */
    result[0] = d[0] + sha512_schedule0(d[1]);
    result[1] = d[1] + sha512_schedule0(n[0]);
  } else if ((insn >> 10 & 3) == 2) { /* sha512su1 */
    result[0] = d[0] + sha512_schedule1(n[0]) + m[0];
    result[1] = d[1] + sha512_schedule1(n[1]) + m[1];
  } else if ((insn >> 10 & 3) == 0) { /* sha512h */
    result[1] = ((m[1] & n[0]) ^ (~m[1] & n[1])) + sha512_sum1(m[1]) + d[1];

    uint64_t t = result[1] + m[0];

    result[0] = ((t & m[1]) ^ (~t & n[0])) + sha512_sum1(t) + d[0];
  } else { /* sha512h2 */
    result[1] = ((n[0] & m[1]) ^ (n[0] & m[0]) ^ (m[1] & m[0])) +
                sha512_sum0(m[0]) + d[1];
    result[0] = ((result[1] & m[0]) ^ (result[1] & m[1]) ^ (m[1] & m[0])) +
                sha512_sum0(result[1]) + d[0];
  }

  d[0] = result[0];
  d[1] = result[1];
}

/* crc32 and crc32c of 1, 2, 4 or 8 bytes, with the polynomials in reversed bit
 * order. */
static void crc32(uint32_t insn, struct mrun_state *s) {
  uint32_t polynomial = insn >> 12 & 1 ? 0x82f63b78 : 0xedb88320;
  uint32_t crc = RN(insn) == 31 ? 0 : (uint32_t)s->x[RN(insn)];
  uint64_t value = RM(insn) == 31 ? 0 : s->x[RM(insn)];
  unsigned bytes = 1u << (insn >> 10 & 3);

  for (unsigned i = 0; i < bytes; i++) {
    crc ^= (value >> i * 8) & 0xff;
    for (int bit = 0; bit < 8; bit++)
      crc = crc >> 1 ^ (polynomial & -(crc & 1));
  }

  if (RD(insn) != 31)
    s->x[RD(insn)] = crc;
}

enum mrun_result emulate_crypto(enum a64_kind kind, uint32_t insn,
                                struct mrun_state *s) {
  if (kind == A64_CRC32) {
    crc32(insn, s);
    return MRUN_DONE;
  }
  if (!s->v)
    return MRUN_UNKNOWN;

  switch (kind) {
  case A64_AES:
    aes(insn, s);
    break;
  case A64_PMULL:
    polynomial_multiply(insn, s);
    break;
  case A64_SHA1:
    sha1(insn, s);
    break;
  case A64_SHA256:
    sha256(insn, s);
    break;
  default:
    sha512(insn, s);
    break;
  }

  return MRUN_DONE;
}
