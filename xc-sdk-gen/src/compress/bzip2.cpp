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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "compress/bzip2.h"

#include <algorithm>
#include <cstring>

namespace compress {

namespace {

const unsigned MaxCodeLength = 20;
const unsigned MaxGroups = 6;
const unsigned MinGroups = 2;
const unsigned GroupSize = 50;
const unsigned MaxSelectors = 18002;
const unsigned MaxAlphabet = 258;
const uint64_t BlockMagic = 0x314159265359ull;
const uint64_t EndMagic = 0x177245385090ull;

// The CRC-32 of bzip2: polynomial 0x04c11db7, most significant bit first.
struct CrcTable {
  CrcTable() {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t value = i << 24;

      for (int bit = 0; bit < 8; bit++)
        value = value & 0x80000000u ? (value << 1) ^ 0x04c11db7u : value << 1;

      table[i] = value;
    }
  }

  uint32_t table[256];
};

const CrcTable &crcTable() {
  static const CrcTable Table;
  return Table;
}

// Reads bits from the input, most significant bit first.
class BitReader {
public:
  BitReader(const uint8_t *data, size_t size)
      : data(data), size(size), pos(0), buffer(0), count(0) {}

  // 'n' is at most 32. False if the input ends.
  bool read(unsigned n, uint32_t &value) {
    while (count < n) {
      if (pos >= size)
        return false;

      buffer = (buffer << 8) | data[pos++];
      count += 8;
    }

    count -= n;
    value = static_cast<uint32_t>((buffer >> count) &
                                  ((static_cast<uint64_t>(1) << n) - 1));
    return true;
  }

  bool bit(uint32_t &value) { return read(1, value); }

  // Drops the bits that are left in the current byte.
  void align() { count -= count % 8; }

  // True if the next bytes (the reader is aligned) are "BZh".
  bool atStreamStart() const {
    return count == 0 && size - pos >= 3 && data[pos] == 'B' &&
           data[pos + 1] == 'Z' && data[pos + 2] == 'h';
  }

  // True if no whole byte is left.
  bool atEnd() const { return pos >= size && count < 8; }

  // The number of bytes that were not used yet.
  size_t remaining() const { return size - pos + count / 8; }

private:
  const uint8_t *data;
  size_t size;
  size_t pos;
  uint64_t buffer;
  unsigned count;
};

// A canonical Huffman code of up to MaxCodeLength bits.
struct Code {
  unsigned minLength;
  unsigned maxLength;
  int32_t limit[MaxCodeLength + 2];
  int32_t base[MaxCodeLength + 2];
  uint16_t perm[MaxAlphabet];

  void build(const uint8_t *lengths, unsigned alphabet) {
    minLength = 32;
    maxLength = 0;
    memset(perm, 0, sizeof(perm));

    for (unsigned i = 0; i < alphabet; i++) {
      minLength = std::min<unsigned>(minLength, lengths[i]);
      maxLength = std::max<unsigned>(maxLength, lengths[i]);
    }

    unsigned pp = 0;

    for (unsigned length = minLength; length <= maxLength; length++) {
      for (unsigned i = 0; i < alphabet; i++) {
        if (lengths[i] == length)
          perm[pp++] = static_cast<uint16_t>(i);
      }
    }

    int32_t counts[MaxCodeLength + 2];
    memset(counts, 0, sizeof(counts));

    for (unsigned i = 0; i < alphabet; i++)
      counts[lengths[i]]++;

    // limit[l] is the last code of length l, base[l] the offset of its
    // first symbol in perm.
    int32_t code = 0;
    int32_t index = 0;

    for (unsigned length = minLength; length <= maxLength; length++) {
      base[length] = index - code;
      code += counts[length];
      index += counts[length];
      limit[length] = code - 1;
      code <<= 1;
    }
  }

  // The next symbol, or -1 if the input ends or the code is not valid.
  int decode(BitReader &reader) const {
    uint32_t bits;

    if (!reader.read(minLength, bits))
      return -1;

    int32_t code = static_cast<int32_t>(bits);

    for (unsigned length = minLength;; length++) {
      if (code <= limit[length]) {
        int32_t index = code + base[length];

        if (index < 0 || index >= static_cast<int32_t>(MaxAlphabet))
          return -1;

        return perm[index];
      }

      if (length >= maxLength)
        return -1;

      uint32_t more;

      if (!reader.bit(more))
        return -1;

      code = (code << 1) | static_cast<int32_t>(more);
    }
  }
};

class Decoder {
public:
  Decoder(const uint8_t *in, size_t inSize, uint8_t *out, size_t outCapacity)
      : reader(in, inSize), out(out), capacity(outCapacity), written(0) {}

  bool run(std::string &error) {
    // Like libbz2, the data after the last stream is ignored.
    do {
      if (!stream(error))
        return false;
    } while (reader.atStreamStart());

    return true;
  }

  size_t size() const { return written; }

private:
  bool stream(std::string &error) {
    uint32_t value;

    if (!reader.read(8, value) || value != 'B' || !reader.read(8, value) ||
        value != 'Z' || !reader.read(8, value) || value != 'h') {
      error = "not a bzip2 stream";
      return false;
    }

    if (!reader.read(8, value) || value < '1' || value > '9') {
      error = "invalid bzip2 block size";
      return false;
    }

    const unsigned blockLimit = (value - '0') * 100000;
    uint32_t combined = 0;

    for (;;) {
      uint32_t high, low;

      if (!reader.read(24, high) || !reader.read(24, low)) {
        error = "truncated bzip2 data";
        return false;
      }

      const uint64_t magic = (static_cast<uint64_t>(high) << 24) | low;

      if (magic == EndMagic) {
        uint32_t stored;

        if (!reader.read(32, stored)) {
          error = "truncated bzip2 data";
          return false;
        }

        if (stored != combined) {
          error = "bzip2 stream checksum mismatch";
          return false;
        }

        reader.align();
        return true;
      }

      if (magic != BlockMagic) {
        error = "corrupt bzip2 data";
        return false;
      }

      uint32_t blockCrc;

      if (!reader.read(32, blockCrc)) {
        error = "truncated bzip2 data";
        return false;
      }

      if (!block(blockLimit, blockCrc, error))
        return false;

      combined = ((combined << 1) | (combined >> 31)) ^ blockCrc;
    }
  }

  bool block(unsigned blockLimit, uint32_t expectedCrc, std::string &error) {
    uint32_t value;

    if (!reader.bit(value)) {
      error = "truncated bzip2 data";
      return false;
    }

    if (value) {
      error = "randomized bzip2 blocks are not supported";
      return false;
    }

    uint32_t origPtr;

    if (!reader.read(24, origPtr)) {
      error = "truncated bzip2 data";
      return false;
    }

    // The bytes that the block uses.
    uint8_t seqToUnseq[256];
    unsigned inUse = 0;
    uint32_t used16;

    if (!reader.read(16, used16)) {
      error = "truncated bzip2 data";
      return false;
    }

    for (unsigned i = 0; i < 16; i++) {
      if (!(used16 & (0x8000u >> i)))
        continue;

      uint32_t bits;

      if (!reader.read(16, bits)) {
        error = "truncated bzip2 data";
        return false;
      }

      for (unsigned j = 0; j < 16; j++) {
        if (bits & (0x8000u >> j))
          seqToUnseq[inUse++] = static_cast<uint8_t>(i * 16 + j);
      }
    }

    if (inUse == 0) {
      error = "corrupt bzip2 data";
      return false;
    }

    const unsigned alphabet = inUse + 2;
    uint32_t groups, selectorCount;

    if (!reader.read(3, groups) || groups < MinGroups || groups > MaxGroups ||
        !reader.read(15, selectorCount) || selectorCount < 1) {
      error = "corrupt bzip2 data";
      return false;
    }

    // The selectors are move-to-front coded in unary.
    selectors.assign(std::min<size_t>(selectorCount, MaxSelectors), 0);
    uint8_t order[MaxGroups];

    for (unsigned i = 0; i < MaxGroups; i++)
      order[i] = static_cast<uint8_t>(i);

    for (uint32_t i = 0; i < selectorCount; i++) {
      unsigned j = 0;

      for (;;) {
        if (!reader.bit(value)) {
          error = "truncated bzip2 data";
          return false;
        }

        if (!value)
          break;

        if (++j >= groups) {
          error = "corrupt bzip2 data";
          return false;
        }
      }

      uint8_t picked = order[j];

      for (; j > 0; j--)
        order[j] = order[j - 1];

      order[0] = picked;

      if (i < MaxSelectors)
        selectors[i] = picked;
    }

    if (selectorCount > MaxSelectors)
      selectorCount = MaxSelectors;

    // The code lengths are delta coded.
    Code codes[MaxGroups];

    for (unsigned t = 0; t < groups; t++) {
      uint8_t lengths[MaxAlphabet];
      uint32_t current;

      if (!reader.read(5, current)) {
        error = "truncated bzip2 data";
        return false;
      }

      for (unsigned i = 0; i < alphabet; i++) {
        for (;;) {
          if (current < 1 || current > MaxCodeLength) {
            error = "corrupt bzip2 data";
            return false;
          }

          if (!reader.bit(value)) {
            error = "truncated bzip2 data";
            return false;
          }

          if (!value)
            break;

          if (!reader.bit(value)) {
            error = "truncated bzip2 data";
            return false;
          }

          current += value ? -1 : 1;
        }

        lengths[i] = static_cast<uint8_t>(current);
      }

      codes[t].build(lengths, alphabet);
    }

    // The symbols: runs of the first byte (RUNA, RUNB), move-to-front
    // indexes, and the end of the block.
    const unsigned endOfBlock = inUse + 1;
    uint8_t mtf[256];

    for (unsigned i = 0; i < 256; i++)
      mtf[i] = static_cast<uint8_t>(i);

    uint32_t counts[256];
    memset(counts, 0, sizeof(counts));
    tt.resize(blockLimit);
    unsigned length = 0;
    unsigned group = 0;
    unsigned left = 0;
    uint32_t run = 0;
    uint32_t runWeight = 1;
    const Code *code = nullptr;

    for (;;) {
      if (left == 0) {
        if (group >= selectorCount) {
          error = "corrupt bzip2 data";
          return false;
        }

        code = &codes[selectors[group++]];
        left = GroupSize;
      }

      left--;
      int symbol = code->decode(reader);

      if (symbol < 0) {
        error = reader.atEnd() ? "truncated bzip2 data" : "corrupt bzip2 data";
        return false;
      }

      if (symbol <= 1) {
        if (runWeight > (1u << 21)) {
          error = "corrupt bzip2 data";
          return false;
        }

        run += runWeight << symbol;
        runWeight <<= 1;
        continue;
      }

      if (run != 0) {
        const uint8_t byte = seqToUnseq[mtf[0]];

        if (run > blockLimit - length) {
          error = "corrupt bzip2 data";
          return false;
        }

        counts[byte] += run;

        for (; run > 0; run--)
          tt[length++] = byte;

        runWeight = 1;
      }

      if (static_cast<unsigned>(symbol) > endOfBlock) {
        error = "corrupt bzip2 data";
        return false;
      }

      if (static_cast<unsigned>(symbol) == endOfBlock)
        break;

      if (length >= blockLimit) {
        error = "corrupt bzip2 data";
        return false;
      }

      const unsigned index = static_cast<unsigned>(symbol) - 1;
      const uint8_t front = mtf[index];
      memmove(mtf + 1, mtf, index);
      mtf[0] = front;
      const uint8_t byte = seqToUnseq[front];
      counts[byte]++;
      tt[length++] = byte;
    }

    if (origPtr >= length) {
      error = "corrupt bzip2 data";
      return false;
    }

    // Undo the Burrows-Wheeler transform: the low byte of tt[] is the
    // symbol, the upper 24 bits link to the next position.
    uint32_t starts[256];
    uint32_t sum = 0;

    for (unsigned i = 0; i < 256; i++) {
      starts[i] = sum;
      sum += counts[i];
    }

    for (unsigned i = 0; i < length; i++) {
      const uint8_t byte = static_cast<uint8_t>(tt[i] & 0xff);
      tt[starts[byte]++] |= i << 8;
    }

    return emit(length, origPtr, expectedCrc, error);
  }

  // Walks the transform and undoes the run length coding of the bytes (four
  // equal bytes are followed by the number of further copies).
  bool emit(unsigned length, uint32_t origPtr, uint32_t expectedCrc,
            std::string &error) {
    const uint32_t *crcValues = crcTable().table;
    uint32_t crc = 0xffffffffu;
    uint32_t position = tt[origPtr] >> 8;
    unsigned sameCount = 0;
    int previous = -1;

    for (unsigned i = 0; i < length; i++) {
      position = tt[position];
      const uint8_t byte = static_cast<uint8_t>(position & 0xff);
      position >>= 8;
      size_t copies = 1;
      uint8_t value = byte;

      if (sameCount == 4) {
        copies = byte;
        value = static_cast<uint8_t>(previous);
        sameCount = 0;
        previous = -1;
      } else {
        if (byte == previous) {
          sameCount++;
        } else {
          previous = byte;
          sameCount = 1;
        }
      }

      if (copies > capacity - written) {
        error = "output too large";
        return false;
      }

      for (size_t c = 0; c < copies; c++) {
        out[written++] = value;
        crc = (crc << 8) ^ crcValues[(crc >> 24) ^ value];
      }
    }

    if (~crc != expectedCrc) {
      error = "bzip2 block checksum mismatch";
      return false;
    }

    return true;
  }

  BitReader reader;
  uint8_t *out;
  size_t capacity;
  size_t written;
  std::vector<uint8_t> selectors;
  std::vector<uint32_t> tt;
};

bool decodeInto(const uint8_t *in, size_t inSize, uint8_t *out,
                size_t outCapacity, size_t &outSize, std::string &error,
                bool &tooLarge) {
  Decoder decoder(in, inSize, out, outCapacity);
  const bool ok = decoder.run(error);
  outSize = decoder.size();
  tooLarge = !ok && error == "output too large";
  return ok;
}

} // unnamed namespace

bool decodeBzip2(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error) {
  bool tooLarge;
  return decodeInto(in, inSize, out, outCapacity, outSize, error, tooLarge);
}

bool decodeBzip2(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
                 size_t maxSize, std::string &error) {
  size_t capacity =
      std::min<size_t>(maxSize, std::max<size_t>(inSize * 8, 4096));

  for (;;) {
    size_t size = 0;
    bool tooLarge;
    out.resize(capacity);

    if (decodeInto(in, inSize, out.data(), capacity, size, error, tooLarge)) {
      out.resize(size);
      return true;
    }

    if (!tooLarge || capacity >= maxSize) {
      out.clear();
      return false;
    }

    capacity = capacity > maxSize / 4 ? maxSize : capacity * 4;
  }
}

} // namespace compress
