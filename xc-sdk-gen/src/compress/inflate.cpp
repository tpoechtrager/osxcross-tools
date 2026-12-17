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

#include "compress/inflate.h"

#include <algorithm>
#include <cstring>

namespace compress {

namespace {

const size_t WindowSize = 32768;
const size_t WindowMask = WindowSize - 1;
// The longest match; a symbol is only decoded if its output fits into the
// window.
const size_t MaxMatch = 258;
const unsigned MaxBits = 15;
const unsigned FastBits = 10;
// The unit of the Adler-32 sums that cannot overflow 32 bits.
const size_t AdlerStep = 5552;

const uint16_t LengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,
                                 15, 17, 19, 23, 27, 31, 35, 43, 51,  59,
                                 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t LengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t DistBase[30] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
    33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t DistExtra[30] = {0, 0, 0, 0, 1, 1, 2,  2,  3,  3,
                               4, 4, 5, 5, 6, 6, 7,  7,  8,  8,
                               9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
// The order of the lengths of the code length code in a dynamic block.
const uint8_t CodeLengthOrder[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                     11, 4,  12, 3, 13, 2, 14, 1, 15};

// A canonical Huffman code. The symbols of codes of up to FastBits bits are
// found with one lookup of the next bits of the stream; longer codes are
// decoded bit by bit.
struct Huffman {
  Huffman() { clear(); }

  void clear() {
    memset(count, 0, sizeof(count));
    memset(fast, 0, sizeof(fast));
  }

  // Builds the code from the lengths of the symbols (0: not used). Returns
  // false if the lengths are not a code: more codes than the lengths allow,
  // or codes that are left over. 'allowSingle' accepts the one code of one
  // bit that deflate allows for the literal and the distance codes (but not
  // for the code that the lengths are sent with).
  bool build(const uint8_t *lengths, unsigned symbols, bool allowSingle) {
    uint16_t offsets[MaxBits + 2];
    uint16_t next[MaxBits + 2];
    clear();

    for (unsigned i = 0; i < symbols; i++)
      count[lengths[i]]++;

    if (count[0] == symbols)
      return true; // no codes at all, valid until a symbol is needed

    int left = 1;

    for (unsigned len = 1; len <= MaxBits; len++) {
      left <<= 1;
      left -= count[len];

      if (left < 0)
        return false; // over-subscribed
    }

    // A code that is not complete is only valid with one code of one bit.
    if (left > 0 &&
        !(allowSingle && count[1] == 1 && symbols - count[0] == 1))
      return false;

    offsets[1] = 0;
    next[1] = 0;
    unsigned code = 0;

    for (unsigned len = 1; len <= MaxBits; len++) {
      offsets[len + 1] = static_cast<uint16_t>(offsets[len] + count[len]);
      code = (code + (len > 1 ? count[len - 1] : 0)) << 1;
      next[len] = static_cast<uint16_t>(code);
    }

    for (unsigned i = 0; i < symbols; i++) {
      unsigned len = lengths[i];

      if (len == 0)
        continue;

      symbol[offsets[len]++] = static_cast<uint16_t>(i);

      if (len <= FastBits) {
        unsigned value = next[len];
        // The code is sent from its most significant bit, the stream is
        // read from the least significant bit.
        unsigned reversed = 0;

        for (unsigned bit = 0; bit < len; bit++)
          reversed |= ((value >> bit) & 1) << (len - 1 - bit);

        for (unsigned fill = reversed; fill < (1u << FastBits);
             fill += 1u << len)
          fast[fill] = static_cast<uint16_t>(len << 9 | i);
      }

      next[len]++;
    }

    return true;
  }

  uint16_t count[MaxBits + 1];
  uint16_t symbol[320];
  uint16_t fast[1 << FastBits];
};

enum DecodeResult { DECODED, TRUNCATED, INVALID };

// Decodes one symbol from the low 'available' bits of 'bits'. 'length' is the
// number of bits that it took.
inline DecodeResult decodeSymbol(const Huffman &huffman, uint64_t bits,
                                 unsigned available, unsigned &length,
                                 unsigned &symbol) {
  unsigned entry = huffman.fast[bits & ((1u << FastBits) - 1)];

  if (entry != 0) {
    length = entry >> 9;

    if (length > available)
      return TRUNCATED;

    symbol = entry & 511;
    return DECODED;
  }

  // A code of more than FastBits bits, or no code: walk through the
  // lengths, as the canonical code is laid out.
  int code = 0;
  int first = 0;
  int index = 0;

  for (unsigned len = 1; len <= MaxBits; len++) {
    if (len > available)
      return TRUNCATED;

    code |= static_cast<int>((bits >> (len - 1)) & 1);
    int count = huffman.count[len];

    if (code - count < first) {
      length = len;
      symbol = huffman.symbol[index + (code - first)];
      return DECODED;
    }

    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }

  return INVALID;
}

uint32_t updateAdler(uint32_t adler, const uint8_t *data, size_t size) {
  uint32_t a = adler & 0xffff;
  uint32_t b = adler >> 16;

  while (size != 0) {
    size_t step = std::min(size, AdlerStep);
    size -= step;

    while (step--) {
      a += *data++;
      b += a;
    }

    a %= 65521;
    b %= 65521;
  }

  return b << 16 | a;
}

} // unnamed namespace

struct Inflater::Impl {
  enum State {
    HEADER,       // the 2 bytes of a zlib stream
    BLOCK_START,  // the 3 bits of a block header
    STORED_START, // LEN and NLEN of a stored block
    STORED_COPY,
    DYNAMIC_START, // the tables of a dynamic block
    SYMBOLS,       // the data of a Huffman block
    TRAILER,       // the Adler-32 of a zlib stream
    FINISHED,
    ERROR
  };

  // What a step of the decoder achieved.
  enum Step {
    STEP_OK,    // it went on, possibly into another state
    STEP_INPUT, // it needs more input
    STEP_FULL   // it needs room in the window, which only delivering gives
  };

  explicit Impl(Format fmt)
      : format(fmt), state(fmt == ZLIB ? HEADER : BLOCK_START),
        lastBlock(false), storedLeft(0), bitBuffer(0), bitCount(0), written(0),
        delivered(0), adler(1), in(nullptr), inSize(0), inPos(0), out(nullptr),
        outSize(0), outPos(0) {}

  Step fail(const char *text) {
    state = ERROR;
    message = text;
    return STEP_OK;
  }

  // The bytes that were decoded and not delivered yet.
  size_t pending() const { return static_cast<size_t>(written - delivered); }

  void deliver();

  Step readHeader();
  Step readBlockStart();
  Step readStoredStart();
  Step copyStored();
  Step readDynamicTables();
  Step decodeSymbols();
  Step readTrailer();

  // The next input bits without using them, up to 64 of them.
  unsigned peek(uint64_t &bits) const;
  void drop(unsigned count);

  void endOfBlock() {
    state = lastBlock ? (format == ZLIB ? TRAILER : FINISHED) : BLOCK_START;
  }

  void put(uint8_t byte) { window[written++ & WindowMask] = byte; }

  Format format;
  State state;
  bool lastBlock;
  uint32_t storedLeft;
  // The bits of the byte that was used in part; fewer than 8.
  uint32_t bitBuffer;
  unsigned bitCount;
  uint64_t written;
  uint64_t delivered;
  uint32_t adler;
  Huffman literals;
  Huffman distances;
  std::string message;
  uint8_t window[WindowSize];

  // The buffers of the current call.
  const uint8_t *in;
  size_t inSize;
  size_t inPos;
  uint8_t *out;
  size_t outSize;
  size_t outPos;
};

unsigned Inflater::Impl::peek(uint64_t &bits) const {
  bits = bitBuffer;
  unsigned available = bitCount;
  size_t pos = inPos;

  if (inSize - pos >= 8) {
    uint64_t word = 0;

    for (unsigned i = 0; i < 8; i++)
      word |= static_cast<uint64_t>(in[pos + i]) << (8 * i);

    bits |= word << bitCount;
    return 64;
  }

  while (pos < inSize) {
    bits |= static_cast<uint64_t>(in[pos++]) << available;
    available += 8;
  }

  return available;
}

void Inflater::Impl::drop(unsigned count) {
  if (count <= bitCount) {
    bitBuffer >>= count;
    bitCount -= count;
    return;
  }

  count -= bitCount;
  inPos += count >> 3;
  unsigned rest = count & 7;

  if (rest != 0) {
    bitBuffer = in[inPos++] >> rest;
    bitCount = 8 - rest;
  } else {
    bitBuffer = 0;
    bitCount = 0;
  }
}

void Inflater::Impl::deliver() {
  size_t count = std::min<size_t>(pending(), outSize - outPos);

  while (count != 0) {
    size_t start = static_cast<size_t>(delivered & WindowMask);
    size_t step = std::min(count, WindowSize - start);
    memcpy(out + outPos, window + start, step);

    if (format == ZLIB)
      adler = updateAdler(adler, window + start, step);

    outPos += step;
    delivered += step;
    count -= step;
  }
}

Inflater::Impl::Step Inflater::Impl::readHeader() {
  uint64_t bits;

  if (peek(bits) < 16)
    return STEP_INPUT;

  unsigned cmf = bits & 0xff;
  unsigned flg = (bits >> 8) & 0xff;

  if ((cmf & 15) != 8 || (cmf >> 4) > 7)
    return fail("unsupported zlib compression method");

  if ((cmf << 8 | flg) % 31 != 0)
    return fail("invalid zlib header");

  if (flg & 0x20)
    return fail("zlib data needs a preset dictionary");

  drop(16);
  state = BLOCK_START;
  return STEP_OK;
}

Inflater::Impl::Step Inflater::Impl::readBlockStart() {
  uint64_t bits;

  if (peek(bits) < 3)
    return STEP_INPUT;

  lastBlock = (bits & 1) != 0;
  unsigned type = (bits >> 1) & 3;
  drop(3);

  if (type == 0) {
    state = STORED_START;
  } else if (type == 1) {
    uint8_t lengths[288];
    unsigned i = 0;

    for (; i < 144; i++)
      lengths[i] = 8;

    for (; i < 256; i++)
      lengths[i] = 9;

    for (; i < 280; i++)
      lengths[i] = 7;

    for (; i < 288; i++)
      lengths[i] = 8;

    literals.build(lengths, 288, true);

    // 32 codes: symbols 30 and 31 exist in the code but are invalid.
    for (i = 0; i < 32; i++)
      lengths[i] = 5;

    distances.build(lengths, 32, true);
    state = SYMBOLS;
  } else if (type == 2) {
    state = DYNAMIC_START;
  } else {
    return fail("invalid deflate block type");
  }

  return STEP_OK;
}

Inflater::Impl::Step Inflater::Impl::readStoredStart() {
  // The rest of the current byte is skipped; what is in the bit buffer
  // belongs to it.
  if (inSize - inPos < 4)
    return STEP_INPUT;

  const uint8_t *p = in + inPos;
  unsigned length = p[0] | p[1] << 8;
  unsigned inverse = p[2] | p[3] << 8;

  if ((length ^ 0xffff) != inverse)
    return fail("corrupt stored block length");

  bitBuffer = 0;
  bitCount = 0;
  inPos += 4;
  storedLeft = length;
  state = STORED_COPY;
  return STEP_OK;
}

Inflater::Impl::Step Inflater::Impl::copyStored() {
  while (storedLeft != 0) {
    size_t free = WindowSize - pending();

    if (free == 0)
      return STEP_FULL;

    size_t step = std::min<size_t>(storedLeft, std::min(free, inSize - inPos));

    if (step == 0)
      return STEP_INPUT;

    for (size_t i = 0; i < step; i++)
      put(in[inPos + i]);

    inPos += step;
    storedLeft -= static_cast<uint32_t>(step);
  }

  endOfBlock();
  return STEP_OK;
}

namespace {

// Reads bits from a copy of the position of the decoder, so that a header
// that is cut off can be read again from its start.
struct BitReader {
  BitReader(const uint8_t *data, size_t size, size_t position,
            uint32_t buffer, unsigned count)
      : in(data), end(size), pos(position), bits(buffer), have(count) {}

  // Makes sure that at least 'want' bits are in the buffer, or as many as
  // the input has. Returns how many there are.
  unsigned fill(unsigned want) {
    while (have < want && pos < end) {
      bits |= static_cast<uint64_t>(in[pos++]) << have;
      have += 8;
    }

    return have;
  }

  bool get(unsigned count, unsigned &value) {
    if (fill(count) < count)
      return false;

    value = static_cast<unsigned>(bits & ((1u << count) - 1));
    bits >>= count;
    have -= count;
    return true;
  }

  const uint8_t *in;
  size_t end;
  size_t pos;
  uint64_t bits;
  unsigned have;
};

} // unnamed namespace

Inflater::Impl::Step Inflater::Impl::readDynamicTables() {
  BitReader reader(in, inSize, inPos, bitBuffer, bitCount);
  unsigned hlit, hdist, hclen;

  if (!reader.get(5, hlit) || !reader.get(5, hdist) || !reader.get(4, hclen))
    return STEP_INPUT;

  hlit += 257;
  hdist += 1;
  hclen += 4;

  if (hlit > 286 || hdist > 30)
    return fail("too many length or distance codes");

  uint8_t lengths[19];
  memset(lengths, 0, sizeof(lengths));

  for (unsigned i = 0; i < hclen; i++) {
    unsigned value;

    if (!reader.get(3, value))
      return STEP_INPUT;

    lengths[CodeLengthOrder[i]] = static_cast<uint8_t>(value);
  }

  Huffman lengthCode;

  if (!lengthCode.build(lengths, 19, false))
    return fail("invalid code length code");

  uint8_t all[286 + 30];
  unsigned index = 0;

  while (index < hlit + hdist) {
    // A code length symbol takes at most 7 bits.
    unsigned available = reader.fill(7);
    unsigned used;
    unsigned symbol;
    DecodeResult result =
        decodeSymbol(lengthCode, reader.bits, available, used, symbol);

    if (result == TRUNCATED)
      return STEP_INPUT;

    if (result == INVALID)
      return fail("invalid code length symbol");

    unsigned ignored;
    reader.get(used, ignored);

    if (symbol < 16) {
      all[index++] = static_cast<uint8_t>(symbol);
      continue;
    }

    unsigned repeat;
    unsigned value = 0;

    if (symbol == 16) {
      if (index == 0)
        return fail("repeat of a code length without a previous one");

      value = all[index - 1];

      if (!reader.get(2, repeat))
        return STEP_INPUT;

      repeat += 3;
    } else if (symbol == 17) {
      if (!reader.get(3, repeat))
        return STEP_INPUT;

      repeat += 3;
    } else {
      if (!reader.get(7, repeat))
        return STEP_INPUT;

      repeat += 11;
    }

    if (index + repeat > hlit + hdist)
      return fail("too many code lengths");

    while (repeat--)
      all[index++] = static_cast<uint8_t>(value);
  }

  if (all[256] == 0)
    return fail("dynamic block without an end of block code");

  if (!literals.build(all, hlit, true))
    return fail("invalid literal/length code");

  if (!distances.build(all + hlit, hdist, true))
    return fail("invalid distance code");

  // The reader may have taken bytes that the tables did not use; whole
  // bytes in its buffer go back to the input.
  while (reader.have >= 8) {
    reader.pos--;
    reader.have -= 8;
  }

  inPos = reader.pos;
  bitBuffer = static_cast<uint32_t>(reader.bits & ((1u << reader.have) - 1));
  bitCount = reader.have;
  state = SYMBOLS;
  return STEP_OK;
}

Inflater::Impl::Step Inflater::Impl::decodeSymbols() {
  while (WindowSize - pending() >= MaxMatch) {
    uint64_t bits;
    unsigned available = peek(bits);
    unsigned length;
    unsigned symbol;
    DecodeResult result =
        decodeSymbol(literals, bits, available, length, symbol);

    if (result == TRUNCATED)
      return STEP_INPUT;

    if (result == INVALID)
      return fail("invalid literal/length code");

    if (symbol < 256) {
      put(static_cast<uint8_t>(symbol));
      drop(length);
      continue;
    }

    if (symbol == 256) {
      drop(length);
      endOfBlock();
      return STEP_OK;
    }

    symbol -= 257;

    if (symbol >= 29)
      return fail("invalid length symbol");

    unsigned extra = LengthExtra[symbol];
    unsigned used = length + extra;

    if (used > available)
      return STEP_INPUT;

    unsigned matchLength = LengthBase[symbol] +
                           static_cast<unsigned>((bits >> length) &
                                                 ((1u << extra) - 1));
    bits >>= used;
    available -= used;
    unsigned distLength;
    unsigned distSymbol;
    result = decodeSymbol(distances, bits, available, distLength, distSymbol);

    if (result == TRUNCATED)
      return STEP_INPUT;

    if (result == INVALID)
      return fail("invalid distance code");

    if (distSymbol >= 30)
      return fail("invalid distance symbol");

    unsigned distExtra = DistExtra[distSymbol];

    if (distLength + distExtra > available)
      return STEP_INPUT;

    unsigned distance = DistBase[distSymbol] +
                        static_cast<unsigned>((bits >> distLength) &
                                              ((1u << distExtra) - 1));

    if (distance > written)
      return fail("distance too far back");

    drop(used + distLength + distExtra);

    // Overlapping copies repeat the bytes just written.
    uint64_t from = written - distance;

    for (unsigned i = 0; i < matchLength; i++)
      window[written++ & WindowMask] = window[from++ & WindowMask];
  }

  return STEP_FULL;
}

Inflater::Impl::Step Inflater::Impl::readTrailer() {
  // The sum covers all of the output, so it must be delivered first.
  if (pending() != 0)
    return STEP_FULL;

  // The Adler-32 starts at the next byte.
  if (inSize - inPos < 4)
    return STEP_INPUT;

  const uint8_t *p = in + inPos;
  uint32_t expected = static_cast<uint32_t>(p[0]) << 24 |
                      static_cast<uint32_t>(p[1]) << 16 |
                      static_cast<uint32_t>(p[2]) << 8 | p[3];

  if (expected != adler)
    return fail("zlib checksum mismatch");

  bitBuffer = 0;
  bitCount = 0;
  inPos += 4;
  state = FINISHED;
  return STEP_OK;
}

Inflater::Inflater(Format format) : impl(new Impl(format)) {}

Inflater::~Inflater() {}

const std::string &Inflater::error() const { return impl->message; }

uint64_t Inflater::totalOut() const { return impl->written; }

Inflater::Status Inflater::inflate(const uint8_t *in, size_t &inSize,
                                   uint8_t *out, size_t &outSize) {
  Impl &self = *impl;
  self.in = in;
  self.inSize = inSize;
  self.inPos = 0;
  self.out = out;
  self.outSize = outSize;
  self.outPos = 0;
  Status status;

  for (;;) {
    self.deliver();

    if (self.state == Impl::ERROR) {
      status = FAILED;
      break;
    }

    if (self.state == Impl::FINISHED) {
      status = self.pending() == 0 ? DONE : NEED_OUTPUT;
      break;
    }

    Impl::Step step = Impl::STEP_OK;

    switch (self.state) {
    case Impl::HEADER:
      step = self.readHeader();
      break;
    case Impl::BLOCK_START:
      step = self.readBlockStart();
      break;
    case Impl::STORED_START:
      step = self.readStoredStart();
      break;
    case Impl::STORED_COPY:
      step = self.copyStored();
      break;
    case Impl::DYNAMIC_START:
      step = self.readDynamicTables();
      break;
    case Impl::SYMBOLS:
      step = self.decodeSymbols();
      break;
    case Impl::TRAILER:
      step = self.readTrailer();
      break;
    default:
      break;
    }

    if (step == Impl::STEP_INPUT) {
      status = NEED_INPUT;
      break;
    }

    // After STEP_FULL the loop delivers again. That frees the window unless
    // the output buffer is full.
    if (step == Impl::STEP_FULL) {
      self.deliver();

      if (self.outPos == self.outSize) {
        status = NEED_OUTPUT;
        break;
      }
    }
  }

  inSize = self.inPos;
  outSize = self.outPos;
  return status;
}

bool inflateAll(Inflater::Format format, const uint8_t *data, size_t size,
                std::vector<uint8_t> &out, size_t maxSize, std::string &error,
                size_t *used) {
  Inflater inflater(format);
  size_t inPos = 0;
  size_t outPos = 0;
  out.clear();

  for (;;) {
    if (out.size() - outPos < 4096)
      out.resize(std::min(maxSize, std::max<size_t>(out.size() * 2, 65536)));

    size_t inSize = size - inPos;
    size_t outSize = out.size() - outPos;
    Inflater::Status status =
        inflater.inflate(data + inPos, inSize, out.data() + outPos, outSize);
    inPos += inSize;
    outPos += outSize;

    if (status == Inflater::DONE) {
      out.resize(outPos);

      if (used)
        *used = inPos;

      return true;
    }

    if (status == Inflater::FAILED) {
      error = inflater.error();
      out.clear();
      return false;
    }

    // All of the input was given, and it is not enough.
    if (status == Inflater::NEED_INPUT) {
      error = "unexpected end of compressed data";
      out.clear();
      return false;
    }

    if (status == Inflater::NEED_OUTPUT && outPos == maxSize) {
      error = "decompressed data is too large";
      out.clear();
      return false;
    }
  }
}

} // namespace compress
