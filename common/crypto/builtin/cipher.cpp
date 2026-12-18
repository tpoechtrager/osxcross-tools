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

#include "common/crypto/builtin/cipher.h"

#include <cstring>

#include "common/crypto/builtin/backend.h"

namespace crypto {
namespace builtin {

namespace {

/*
 * AES (FIPS 197)
 */

// Multiplication in GF(2^8) modulo x^8 + x^4 + x^3 + x + 1 (FIPS 197, 4.2).
uint8_t multiply(uint8_t a, uint8_t b) {
  uint8_t product = 0;

  while (b) {
    if (b & 1)
      product ^= a;

    a = static_cast<uint8_t>((a << 1) ^ (a & 0x80 ? 0x1b : 0));
    b >>= 1;
  }

  return product;
}

struct SBoxes {
  uint8_t forward[256];
  uint8_t inverse[256];

  // FIPS 197, 5.1.1: the multiplicative inverse followed by the affine
  // transformation.
  SBoxes() {
    for (unsigned b = 0; b < 256; ++b) {
      uint8_t inverseOfB = 0;

      for (unsigned c = 1; b && c < 256; ++c) {
        if (multiply(static_cast<uint8_t>(b), static_cast<uint8_t>(c)) == 1)
          inverseOfB = static_cast<uint8_t>(c);
      }

      unsigned s = inverseOfB;
      unsigned x = inverseOfB;

      for (int i = 0; i < 4; ++i) {
        x = ((x << 1) | (x >> 7)) & 0xff;
        s ^= x;
      }

      forward[b] = static_cast<uint8_t>(s ^ 0x63);
    }

    for (unsigned b = 0; b < 256; ++b)
      inverse[forward[b]] = static_cast<uint8_t>(b);
  }
};

const SBoxes &getSBoxes() {
  static const SBoxes Instance;
  return Instance;
}

/*
 * DES (FIPS 46-3). Bit 1 of the tables is the most significant bit.
 */

const uint8_t InitialPermutation[64] = {
    58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
    62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
    57, 49, 41, 33, 25, 17, 9,  1, 59, 51, 43, 35, 27, 19, 11, 3,
    61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};

const uint8_t Expansion[48] = {
    32, 1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,  8,  9,  10, 11,
    12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21,
    22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1};

const uint8_t Permutation[32] = {16, 7, 20, 21, 29, 12, 28, 17,
                                 1,  15, 23, 26, 5,  18, 31, 10,
                                 2,  8,  24, 14, 32, 27, 3,  9,
                                 19, 13, 30, 6,  22, 11, 4,  25};

const uint8_t PermutedChoice1[56] = {
    57, 49, 41, 33, 25, 17, 9,  1,  58, 50, 42, 34, 26, 18,
    10, 2,  59, 51, 43, 35, 27, 19, 11, 3,  60, 52, 44, 36,
    63, 55, 47, 39, 31, 23, 15, 7,  62, 54, 46, 38, 30, 22,
    14, 6,  61, 53, 45, 37, 29, 21, 13, 5,  28, 20, 12, 4};

const uint8_t PermutedChoice2[48] = {
    14, 17, 11, 24, 1,  5,  3,  28, 15, 6,  21, 10, 23, 19, 12, 4,
    26, 8,  16, 7,  27, 20, 13, 2,  41, 52, 31, 37, 47, 55, 30, 40,
    51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};

const uint8_t KeyShifts[16] = {1, 1, 2, 2, 2, 2, 2, 2,
                               1, 2, 2, 2, 2, 2, 2, 1};

const uint8_t SubstitutionBoxes[8][64] = {
    {14, 4,  13, 1, 2,  15, 11, 8,  3,  10, 6,  12, 5,  9,  0, 7,
     0,  15, 7,  4, 14, 2,  13, 1,  10, 6,  12, 11, 9,  5,  3, 8,
     4,  1,  14, 8, 13, 6,  2,  11, 15, 12, 9,  7,  3,  10, 5, 0,
     15, 12, 8,  2, 4,  9,  1,  7,  5,  11, 3,  14, 10, 0,  6, 13},
    {15, 1,  8,  14, 6,  11, 3,  4,  9,  7, 2,  13, 12, 0, 5,  10,
     3,  13, 4,  7,  15, 2,  8,  14, 12, 0, 1,  10, 6,  9, 11, 5,
     0,  14, 7,  11, 10, 4,  13, 1,  5,  8, 12, 6,  9,  3, 2,  15,
     13, 8,  10, 1,  3,  15, 4,  2,  11, 6, 7,  12, 0,  5, 14, 9},
    {10, 0,  9,  14, 6, 3,  15, 5,  1,  13, 12, 7,  11, 4,  2,  8,
     13, 7,  0,  9,  3, 4,  6,  10, 2,  8,  5,  14, 12, 11, 15, 1,
     13, 6,  4,  9,  8, 15, 3,  0,  11, 1,  2,  12, 5,  10, 14, 7,
     1,  10, 13, 0,  6, 9,  8,  7,  4,  15, 14, 3,  11, 5,  2,  12},
    {7,  13, 14, 3, 0,  6,  9,  10, 1,  2, 8, 5,  11, 12, 4,  15,
     13, 8,  11, 5, 6,  15, 0,  3,  4,  7, 2, 12, 1,  10, 14, 9,
     10, 6,  9,  0, 12, 11, 7,  13, 15, 1, 3, 14, 5,  2,  8,  4,
     3,  15, 0,  6, 10, 1,  13, 8,  9,  4, 5, 11, 12, 7,  2,  14},
    {2,  12, 4,  1,  7,  10, 11, 6,  8,  5,  3,  15, 13, 0, 14, 9,
     14, 11, 2,  12, 4,  7,  13, 1,  5,  0,  15, 10, 3,  9, 8,  6,
     4,  2,  1,  11, 10, 13, 7,  8,  15, 9,  12, 5,  6,  3, 0,  14,
     11, 8,  12, 7,  1,  14, 2,  13, 6,  15, 0,  9,  10, 4, 5,  3},
    {12, 1,  10, 15, 9, 2,  6,  8,  0,  13, 3,  4,  14, 7,  5,  11,
     10, 15, 4,  2,  7, 12, 9,  5,  6,  1,  13, 14, 0,  11, 3,  8,
     9,  14, 15, 5,  2, 8,  12, 3,  7,  0,  4,  10, 1,  13, 11, 6,
     4,  3,  2,  12, 9, 5,  15, 10, 11, 14, 1,  7,  6,  0,  8,  13},
    {4,  11, 2,  14, 15, 0, 8,  13, 3,  12, 9, 7,  5,  10, 6, 1,
     13, 0,  11, 7,  4,  9, 1,  10, 14, 3,  5, 12, 2,  15, 8, 6,
     1,  4,  11, 13, 12, 3, 7,  14, 10, 15, 6, 8,  0,  5,  9, 2,
     6,  11, 13, 8,  1,  4, 10, 7,  9,  5,  0, 15, 14, 2,  3, 12},
    {13, 2,  8,  4, 6,  15, 11, 1,  10, 9,  3,  14, 5,  0,  12, 7,
     1,  15, 13, 8, 10, 3,  7,  4,  12, 5,  6,  11, 0,  14, 9,  2,
     7,  11, 4,  1, 9,  12, 14, 2,  0,  6,  10, 13, 15, 3,  5,  8,
     2,  1,  14, 7, 4,  10, 8,  13, 15, 12, 9,  0,  3,  5,  6,  11}};

// Picks bits of 'input', which has 'inputBits' bits, by a table with
// positions counted from 1 at the most significant bit.
uint64_t permute(uint64_t input, unsigned inputBits, const uint8_t *table,
                 unsigned outputBits) {
  uint64_t output = 0;

  for (unsigned i = 0; i < outputBits; ++i)
    output = output << 1 | ((input >> (inputBits - table[i])) & 1);

  return output;
}

void makeDesSubkeys(const uint8_t *key, uint64_t subkeys[16]) {
  uint64_t value = 0;

  for (int i = 0; i < 8; ++i)
    value = value << 8 | key[i];

  const uint64_t choice = permute(value, 64, PermutedChoice1, 56);
  uint32_t c = static_cast<uint32_t>(choice >> 28) & 0x0fffffff;
  uint32_t d = static_cast<uint32_t>(choice) & 0x0fffffff;

  for (int round = 0; round < 16; ++round) {
    for (unsigned shift = 0; shift < KeyShifts[round]; ++shift) {
      c = ((c << 1) | (c >> 27)) & 0x0fffffff;
      d = ((d << 1) | (d >> 27)) & 0x0fffffff;
    }

    subkeys[round] = permute(static_cast<uint64_t>(c) << 28 | d, 56,
                             PermutedChoice2, 48);
  }
}

uint32_t feistel(uint32_t half, uint64_t subkey) {
  const uint64_t mixed = permute(half, 32, Expansion, 48) ^ subkey;
  uint32_t substituted = 0;

  for (int box = 0; box < 8; ++box) {
    const unsigned bits = static_cast<unsigned>(mixed >> (42 - 6 * box)) & 63;
    // The outer bits select the row, the inner four the column.
    const unsigned row = (bits >> 4 & 2) | (bits & 1);
    const unsigned column = bits >> 1 & 15;
    substituted = substituted << 4 | SubstitutionBoxes[box][row * 16 + column];
  }

  return static_cast<uint32_t>(permute(substituted, 32, Permutation, 32));
}

uint64_t runDes(uint64_t block, const uint64_t subkeys[16], bool decrypt) {
  static const struct FinalPermutation {
    uint8_t table[64];
    FinalPermutation() {
      for (uint8_t i = 0; i < 64; ++i)
        table[InitialPermutation[i] - 1] = static_cast<uint8_t>(i + 1);
    }
  } Final;

  const uint64_t permuted = permute(block, 64, InitialPermutation, 64);
  uint32_t left = static_cast<uint32_t>(permuted >> 32);
  uint32_t right = static_cast<uint32_t>(permuted);

  for (int round = 0; round < 16; ++round) {
    const uint32_t next =
        left ^ feistel(right, subkeys[decrypt ? 15 - round : round]);
    left = right;
    right = next;
  }

  return permute(static_cast<uint64_t>(right) << 32 | left, 64, Final.table,
                 64);
}

/*
 * RC2 (RFC 2268)
 */

// PITABLE of RFC 2268, 2: a permutation of 0 to 255 from the digits of pi.
const uint8_t PiTable[256] = {
    0xd9, 0x78, 0xf9, 0xc4, 0x19, 0xdd, 0xb5, 0xed, 0x28, 0xe9, 0xfd, 0x79,
    0x4a, 0xa0, 0xd8, 0x9d, 0xc6, 0x7e, 0x37, 0x83, 0x2b, 0x76, 0x53, 0x8e,
    0x62, 0x4c, 0x64, 0x88, 0x44, 0x8b, 0xfb, 0xa2, 0x17, 0x9a, 0x59, 0xf5,
    0x87, 0xb3, 0x4f, 0x13, 0x61, 0x45, 0x6d, 0x8d, 0x09, 0x81, 0x7d, 0x32,
    0xbd, 0x8f, 0x40, 0xeb, 0x86, 0xb7, 0x7b, 0x0b, 0xf0, 0x95, 0x21, 0x22,
    0x5c, 0x6b, 0x4e, 0x82, 0x54, 0xd6, 0x65, 0x93, 0xce, 0x60, 0xb2, 0x1c,
    0x73, 0x56, 0xc0, 0x14, 0xa7, 0x8c, 0xf1, 0xdc, 0x12, 0x75, 0xca, 0x1f,
    0x3b, 0xbe, 0xe4, 0xd1, 0x42, 0x3d, 0xd4, 0x30, 0xa3, 0x3c, 0xb6, 0x26,
    0x6f, 0xbf, 0x0e, 0xda, 0x46, 0x69, 0x07, 0x57, 0x27, 0xf2, 0x1d, 0x9b,
    0xbc, 0x94, 0x43, 0x03, 0xf8, 0x11, 0xc7, 0xf6, 0x90, 0xef, 0x3e, 0xe7,
    0x06, 0xc3, 0xd5, 0x2f, 0xc8, 0x66, 0x1e, 0xd7, 0x08, 0xe8, 0xea, 0xde,
    0x80, 0x52, 0xee, 0xf7, 0x84, 0xaa, 0x72, 0xac, 0x35, 0x4d, 0x6a, 0x2a,
    0x96, 0x1a, 0xd2, 0x71, 0x5a, 0x15, 0x49, 0x74, 0x4b, 0x9f, 0xd0, 0x5e,
    0x04, 0x18, 0xa4, 0xec, 0xc2, 0xe0, 0x41, 0x6e, 0x0f, 0x51, 0xcb, 0xcc,
    0x24, 0x91, 0xaf, 0x50, 0xa1, 0xf4, 0x70, 0x39, 0x99, 0x7c, 0x3a, 0x85,
    0x23, 0xb8, 0xb4, 0x7a, 0xfc, 0x02, 0x36, 0x5b, 0x25, 0x55, 0x97, 0x31,
    0x2d, 0x5d, 0xfa, 0x98, 0xe3, 0x8a, 0x92, 0xae, 0x05, 0xdf, 0x29, 0x10,
    0x67, 0x6c, 0xba, 0xc9, 0xd3, 0x00, 0xe6, 0xcf, 0xe1, 0x9e, 0xa8, 0x2c,
    0x63, 0x16, 0x01, 0x3f, 0x58, 0xe2, 0x89, 0xa9, 0x0d, 0x38, 0x34, 0x1b,
    0xab, 0x33, 0xff, 0xb0, 0xbb, 0x48, 0x0c, 0x5f, 0xb9, 0xb1, 0xcd, 0x2e,
    0xc5, 0xf3, 0xdb, 0x47, 0xe5, 0xa5, 0x9c, 0x77, 0x0a, 0xa6, 0x20, 0x68,
    0xfe, 0x7f, 0xc1, 0xad};

uint16_t rotateRight16(uint16_t value, unsigned bits) {
  return static_cast<uint16_t>(value >> bits | value << (16 - bits));
}

} // unnamed namespace

Aes::Aes(const uint8_t *key, size_t keySize) {
  // FIPS 197, 5.2: words of 4 bytes, Nk of them from the key.
  const SBoxes &boxes = getSBoxes();
  const unsigned keyWords = static_cast<unsigned>(keySize / 4);
  rounds = keyWords + 6;
  uint8_t words[60][4];
  uint8_t roundConstant = 1;
  memcpy(words, key, keySize);

  for (unsigned i = keyWords; i < 4 * (rounds + 1); ++i) {
    uint8_t temp[4];
    memcpy(temp, words[i - 1], 4);

    if (i % keyWords == 0) {
      const uint8_t first = temp[0];
      temp[0] = static_cast<uint8_t>(boxes.forward[temp[1]] ^ roundConstant);
      temp[1] = boxes.forward[temp[2]];
      temp[2] = boxes.forward[temp[3]];
      temp[3] = boxes.forward[first];
      roundConstant = multiply(roundConstant, 2);
    } else if (keyWords > 6 && i % keyWords == 4) {
      for (uint8_t &byte : temp)
        byte = boxes.forward[byte];
    }

    for (int j = 0; j < 4; ++j)
      words[i][j] = static_cast<uint8_t>(words[i - keyWords][j] ^ temp[j]);
  }

  for (unsigned round = 0; round <= rounds; ++round)
    memcpy(roundKeys[round], words[4 * round], 16);
}

void Aes::decryptBlock(const uint8_t *in, uint8_t *out) const {
  // FIPS 197, 5.3: the inverse cipher. The state is in the order of the
  // input: byte 4 * column + row.
  const SBoxes &boxes = getSBoxes();
  uint8_t state[16];

  for (int i = 0; i < 16; ++i)
    state[i] = static_cast<uint8_t>(in[i] ^ roundKeys[rounds][i]);

  for (unsigned round = rounds; round-- > 0;) {
    uint8_t shifted[16];

    // InvShiftRows and InvSubBytes.
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row)
        shifted[4 * ((column + row) % 4) + row] =
            boxes.inverse[state[4 * column + row]];
    }

    for (int i = 0; i < 16; ++i)
      state[i] = static_cast<uint8_t>(shifted[i] ^ roundKeys[round][i]);

    if (round == 0)
      break;

    // InvMixColumns.
    for (int column = 0; column < 4; ++column) {
      uint8_t *c = state + 4 * column;
      const uint8_t a0 = c[0], a1 = c[1], a2 = c[2], a3 = c[3];
      c[0] = static_cast<uint8_t>(multiply(a0, 14) ^ multiply(a1, 11) ^
                                  multiply(a2, 13) ^ multiply(a3, 9));
      c[1] = static_cast<uint8_t>(multiply(a0, 9) ^ multiply(a1, 14) ^
                                  multiply(a2, 11) ^ multiply(a3, 13));
      c[2] = static_cast<uint8_t>(multiply(a0, 13) ^ multiply(a1, 9) ^
                                  multiply(a2, 14) ^ multiply(a3, 11));
      c[3] = static_cast<uint8_t>(multiply(a0, 11) ^ multiply(a1, 13) ^
                                  multiply(a2, 9) ^ multiply(a3, 14));
    }
  }

  memcpy(out, state, 16);
}

TripleDes::TripleDes(const uint8_t *key) {
  for (int i = 0; i < 3; ++i)
    makeDesSubkeys(key + 8 * i, subkeys[i]);
}

void TripleDes::decryptBlock(const uint8_t *in, uint8_t *out) const {
  // SP 800-67, 3.2: decrypt with the third key, encrypt with the second,
  // decrypt with the first.
  uint64_t block = 0;

  for (int i = 0; i < 8; ++i)
    block = block << 8 | in[i];

  block = runDes(block, subkeys[2], /*decrypt=*/true);
  block = runDes(block, subkeys[1], /*decrypt=*/false);
  block = runDes(block, subkeys[0], /*decrypt=*/true);

  for (int i = 7; i >= 0; --i) {
    out[i] = static_cast<uint8_t>(block);
    block >>= 8;
  }
}

Rc2::Rc2(const uint8_t *key, size_t keySize) {
  // RFC 2268, 2: the key expansion with T1 = 8 * keySize effective bits,
  // so that T8 = keySize and TM = 255.
  uint8_t l[128];
  const size_t t8 = keySize;
  memcpy(l, key, keySize);

  for (size_t i = keySize; i < 128; ++i)
    l[i] = PiTable[(l[i - 1] + l[i - keySize]) & 0xff];

  l[128 - t8] = PiTable[l[128 - t8]];

  for (size_t i = 128 - t8; i-- > 0;)
    l[i] = PiTable[l[i + 1] ^ l[i + t8]];

  for (int i = 0; i < 64; ++i)
    expandedKey[i] = static_cast<uint16_t>(l[2 * i] | l[2 * i + 1] << 8);
}

void Rc2::decryptBlock(const uint8_t *in, uint8_t *out) const {
  // RFC 2268, 4: the inverse of 5 mixing rounds, a mashing round, 6 mixing
  // rounds, a mashing round and 5 mixing rounds, from the last one back.
  static const unsigned Shifts[4] = {1, 2, 3, 5};
  uint16_t r[4];
  int j = 63;

  for (int i = 0; i < 4; ++i)
    r[i] = static_cast<uint16_t>(in[2 * i] | in[2 * i + 1] << 8);

  for (int round = 16; round-- > 0;) {
    for (int i = 4; i-- > 0;) {
      r[i] = rotateRight16(r[i], Shifts[i]);
      const uint16_t a = r[(i + 3) % 4];
      const uint16_t b = r[(i + 2) % 4];
      const uint16_t c = r[(i + 1) % 4];
      r[i] = static_cast<uint16_t>(r[i] - expandedKey[j--] - (a & b) -
                                   (~a & c));
    }

    // The mashing rounds come after the 5th and the 11th mixing round.
    if (round == 11 || round == 5) {
      for (int i = 4; i-- > 0;)
        r[i] = static_cast<uint16_t>(r[i] -
                                     expandedKey[r[(i + 3) % 4] & 63]);
    }
  }

  for (int i = 0; i < 4; ++i) {
    out[2 * i] = static_cast<uint8_t>(r[i]);
    out[2 * i + 1] = static_cast<uint8_t>(r[i] >> 8);
  }
}

namespace {

template <typename Cipher>
void decryptBlocks(const Cipher &cipher, const Bytes &iv, const Bytes &input,
                   Bytes &output) {
  const size_t blockSize = Cipher::BlockSize;
  Bytes previous = iv;
  output.resize(input.size());

  for (size_t pos = 0; pos < input.size(); pos += blockSize) {
    cipher.decryptBlock(input.data() + pos, output.data() + pos);

    for (size_t i = 0; i < blockSize; ++i)
      output[pos + i] ^= previous[i];

    previous.assign(input.begin() + static_cast<ptrdiff_t>(pos),
                    input.begin() + static_cast<ptrdiff_t>(pos + blockSize));
  }
}

} // unnamed namespace

bool BuiltinBackend::decryptCBC(BlockCipher cipher, const Bytes &key,
                                const Bytes &iv, const Bytes &input,
                                Bytes &output, std::string &error) const {
  const size_t blockSize = getBlockSize(cipher);
  const bool keyFits =
      (cipher == AES &&
       (key.size() == 16 || key.size() == 24 || key.size() == 32)) ||
      (cipher == TRIPLE_DES && key.size() == 24) ||
      (cipher == RC2 && !key.empty() && key.size() <= 128);

  if (!keyFits) {
    error = "unsupported cipher or key size";
    return false;
  }

  if (iv.size() != blockSize || input.size() % blockSize) {
    error = "the input or the initialization vector does not fit the "
            "block size";
    return false;
  }

  Bytes result;

  if (cipher == AES)
    decryptBlocks(Aes(key.data(), key.size()), iv, input, result);
  else if (cipher == TRIPLE_DES)
    decryptBlocks(TripleDes(key.data()), iv, input, result);
  else
    decryptBlocks(Rc2(key.data(), key.size()), iv, input, result);

  output = result;
  return true;
}

} // namespace builtin
} // namespace crypto
