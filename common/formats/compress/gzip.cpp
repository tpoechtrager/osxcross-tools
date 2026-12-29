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

#include "common/formats/compress/gzip.h"

#include <libdeflate.h>

#include <algorithm>
#include <cstring>

namespace compress {

namespace {

const size_t InputSize = 64u << 10;
// The output buffer has the window of 32 KiB and the bytes that were decoded
// after the last write.
const size_t WindowSize = 32u << 10;
const size_t OutputSize = 2 * WindowSize;
const int MaxBits = 15;
// The longest codes of the fixed tables and of the code of the lengths (a
// length of it has 3 bits).
const int FixedLiteralBits = 9;
const int FixedDistanceBits = 5;
const int CodeLengthBits = 7;

const uint16_t LengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10,  11,  13,
                                 15, 17, 19, 23, 27, 31, 35, 43,  51,  59,
                                 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t LengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t DistanceBase[30] = {
    1,    2,    3,    4,    5,    7,     9,     13,    17,    25,
    33,   49,   65,   97,   129,  193,   257,   385,   513,   769,
    1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
const uint8_t DistanceExtra[30] = {0, 0, 0, 0, 1, 1, 2,  2,  3,  3,
                                   4, 4, 5, 5, 6, 6, 7,  7,  8,  8,
                                   9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
// The order of the lengths in the header of a dynamic block.
const uint8_t LengthCodeOrder[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                     11, 4,  12, 3, 13, 2, 14, 1, 15};

// A Huffman code as a table that is indexed by the next 'bits' bits of the
// input, the first bit being the lowest. An entry is the symbol times 16
// plus the length of its code; 0 is no code.
struct HuffmanTable {
  // 'maxBits' is the longest code that the table can take.
  explicit HuffmanTable(int maxBits)
      : bits(1), entries(size_t(1) << maxBits, 0) {}

  // Builds the table from the code lengths of the symbols (0: not used).
  // Fails if the code is oversubscribed or incomplete. As in zlib, an
  // incomplete code is accepted if no symbol has a code (a block that does
  // not use the alphabet) and, with 'allowSingle', if one symbol has a code
  // of one bit (RFC 1951, section 3.2.7). The code of the code lengths must
  // be complete.
  bool build(const uint8_t *lengths, size_t count, bool allowSingle) {
    unsigned counts[MaxBits + 1] = {0};
    size_t used = 0;
    int longest = 1;

    for (size_t i = 0; i < count; i++) {
      if (lengths[i] != 0) {
        counts[lengths[i]]++;
        used++;
        longest = std::max<int>(longest, lengths[i]);
      }
    }

    int left = 1;

    for (int length = 1; length <= MaxBits; length++) {
      left = (left << 1) - static_cast<int>(counts[length]);

      if (left < 0)
        return false;
    }

    if (left > 0 && used != 0 && !(allowSingle && used == 1 && longest == 1))
      return false;

    if (size_t(1) << longest > entries.size())
      return false;

    bits = longest;
    std::fill(entries.begin(), entries.begin() + (size_t(1) << bits), 0);
    unsigned next[MaxBits + 1] = {0};
    unsigned code = 0;

    for (int length = 1; length <= MaxBits; length++) {
      code = (code + counts[length - 1]) << 1;
      next[length] = code;
    }

    for (size_t symbol = 0; symbol < count; symbol++) {
      const int length = lengths[symbol];

      if (length == 0)
        continue;

      // The codes go into the stream from their most significant bit.
      const unsigned value = next[length]++;
      unsigned reversed = 0;

      for (int i = 0; i < length; i++)
        reversed |= ((value >> i) & 1) << (length - 1 - i);

      for (size_t index = reversed; index < (size_t(1) << bits);
           index += size_t(1) << length)
        entries[index] = static_cast<uint16_t>(symbol << 4 | length);
    }

    return true;
  }

  int bits;
  std::vector<uint16_t> entries;
};

class Inflater {
public:
  // 'zlib': the stream is one zlib stream (RFC 1950) instead of gzip members.
  Inflater(StreamInput &input, Sink &output, bool zlib)
      : input(input), output(output), zlib(zlib), adler(1),
        inputBuffer(InputSize),
        outputBuffer(OutputSize), inputPos(0), inputEnd(0), inputDone(false),
        inputFailed(false), headerCrc(0), bitBuffer(0), bitCount(0),
        outputPos(0), written(0), crc(0), total(0), literals(MaxBits),
        distances(MaxBits), fixedLiterals(FixedLiteralBits),
        fixedDistances(FixedDistanceBits), fixedBuilt(false),
        literalCode(&literals), distanceCode(&distances), inputBase(0),
        lastBlock(0) {}

  // 'single': the input is one gzip member with nothing after it.
  bool run(bool single, std::string &error);

  // Decodes one raw deflate stream that the input ends with.
  bool raw(std::string &error);

  // Reads one raw deflate stream and returns, in bits, where the header of its
  // last block starts and where the stream ends.
  bool scan(uint64_t &lastHeader, uint64_t &end, std::string &error);

private:
  bool fail(const char *text) {
    if (reason.empty())
      reason = text;

    return false;
  }

  bool pull();
  void refill();
  bool getBits(int count, unsigned &value);
  bool headerByte(unsigned &value);
  bool decodeSymbol(const HuffmanTable &table, unsigned &symbol);
  void alignToByte();
  bool flush();
  bool makeRoom();
  bool header();
  bool trailer();
  bool blocks();
  bool storedBlock();
  bool fixedTables();
  bool dynamicTables();
  bool codedBlock();
  bool copyMatch(unsigned length, unsigned distance);

  StreamInput &input;
  Sink &output;
  bool zlib;
  uint32_t adler; // of the bytes that were written (zlib)
  std::string reason;
  std::vector<uint8_t> inputBuffer;
  std::vector<uint8_t> outputBuffer;
  size_t inputPos;
  size_t inputEnd;
  bool inputDone;
  bool inputFailed; // reading the input failed (not: it ended)
  uint32_t headerCrc; // of the bytes of the header read so far
  uint64_t bitBuffer;
  int bitCount;
  size_t outputPos; // where the next byte goes
  size_t written;   // the bytes before it were written to the sink
  uint32_t crc;     // of the bytes that were written
  uint64_t total;   // their number, in this member
  // The codes of a dynamic block, rebuilt for each block; and the fixed
  // codes, built when the first block that uses them comes.
  HuffmanTable literals;
  HuffmanTable distances;
  HuffmanTable fixedLiterals;
  HuffmanTable fixedDistances;
  bool fixedBuilt;
  // The codes of the block that is decoded.
  const HuffmanTable *literalCode;
  const HuffmanTable *distanceCode;
  uint64_t inputBase; // bytes of the input before the buffer
  uint64_t lastBlock; // the bit where the header of the last block started

  uint64_t bitPosition() const {
    return (inputBase + inputPos) * 8 - static_cast<uint64_t>(bitCount);
  }
};

// Reads the next part of the input. False at the end or if reading fails.
bool Inflater::pull() {
  if (inputDone)
    return false;

  size_t count = 0;

  if (!input.read(inputBuffer.data(), inputBuffer.size(), count, reason)) {
    inputDone = true;
    inputFailed = true;

    if (reason.empty())
      reason = "cannot read the gzip data";

    return false;
  }

  inputBase += inputEnd;
  inputPos = 0;
  inputEnd = count;

  if (count == 0)
    inputDone = true;

  return count != 0;
}

// Fills the bit buffer with whole bytes up to 57 bits or the end of the
// input.
void Inflater::refill() {
  while (bitCount <= 56) {
    if (inputPos == inputEnd && !pull())
      return;

    bitBuffer |= static_cast<uint64_t>(inputBuffer[inputPos++]) << bitCount;
    bitCount += 8;
  }
}

bool Inflater::getBits(int count, unsigned &value) {
  if (bitCount < count) {
    refill();

    if (bitCount < count)
      return fail("the gzip data ends too early");
  }

  value = static_cast<unsigned>(bitBuffer & ((uint64_t(1) << count) - 1));
  bitBuffer >>= count;
  bitCount -= count;
  return true;
}

// A byte of the header, which the CRC of the header covers.
bool Inflater::headerByte(unsigned &value) {
  if (!getBits(8, value))
    return false;

  const uint8_t byte = static_cast<uint8_t>(value);
  headerCrc = libdeflate_crc32(headerCrc, &byte, 1);
  return true;
}

bool Inflater::decodeSymbol(const HuffmanTable &table, unsigned &symbol) {
  if (bitCount < MaxBits)
    refill();

  const uint16_t entry =
      table.entries[bitBuffer & ((uint64_t(1) << table.bits) - 1)];
  const int length = entry & 15;

  if (length == 0)
    return fail(bitCount < table.bits ? "the gzip data ends too early"
                                      : "invalid Huffman code in gzip data");

  if (length > bitCount)
    return fail("the gzip data ends too early");

  bitBuffer >>= length;
  bitCount -= length;
  symbol = entry >> 4;
  return true;
}

void Inflater::alignToByte() {
  const int extra = bitCount & 7;
  bitBuffer >>= extra;
  bitCount -= extra;
}

// Writes the bytes that were not written yet.
bool Inflater::flush() {
  if (outputPos > written) {
    const uint8_t *data = outputBuffer.data() + written;
    const size_t size = outputPos - written;
    if (zlib)
      adler = libdeflate_adler32(adler, data, size);
    else
      crc = libdeflate_crc32(crc, data, size);

    total += size;
    written = outputPos;

    if (!output.write(data, size))
      return fail("cannot write the decoded data");
  }

  return true;
}

// Makes room if the buffer is full: writes it out and moves the window to
// its start.
bool Inflater::makeRoom() {
  if (outputPos < OutputSize)
    return true;

  if (!flush())
    return false;

  memmove(outputBuffer.data(), outputBuffer.data() + WindowSize, WindowSize);
  outputPos = WindowSize;
  written = WindowSize;
  return true;
}

bool Inflater::header() {
  unsigned id1, id2, method, flags, ignored;
  headerCrc = 0;

  if (zlib) {
    unsigned cmf, flg;

    if (!getBits(8, cmf) || !getBits(8, flg))
      return false;

    if ((cmf & 15) != 8 || (cmf >> 4) > 7)
      return fail("unsupported zlib compression method");

    if ((cmf << 8 | flg) % 31 != 0)
      return fail("invalid zlib header");

    if (flg & 0x20)
      return fail("zlib data needs a preset dictionary");

    return true;
  }

  if (!headerByte(id1) || !headerByte(id2) || !headerByte(method) ||
      !headerByte(flags))
    return false;

  if (id1 != 0x1f || id2 != 0x8b)
    return fail("not a gzip stream");

  if (method != 8)
    return fail("unknown compression method in gzip data");

  if ((flags & 0xe0) != 0)
    return fail("unknown flags in the gzip header");

  // The time, the extra flags and the operating system.
  for (int i = 0; i < 6; i++) {
    if (!headerByte(ignored))
      return false;
  }

  if (flags & 4) {
    unsigned low, high;

    if (!headerByte(low) || !headerByte(high))
      return false;

    for (unsigned i = 0; i < (low | high << 8); i++) {
      if (!headerByte(ignored))
        return false;
    }
  }

  // The name and the comment end with a zero byte.
  for (unsigned mask : {8u, 16u}) {
    if (flags & mask) {
      do {
        if (!headerByte(ignored))
          return false;
      } while (ignored != 0);
    }
  }

  if (flags & 2) {
    // The low 16 bits of the CRC-32 of the header before this field.
    const uint32_t expected = headerCrc & 0xffff;
    unsigned crc16;

    if (!getBits(16, crc16))
      return false;

    if (crc16 != expected)
      return fail("the checksum of the gzip header is wrong");
  }

  return true;
}

bool Inflater::trailer() {
  alignToByte();

  if (!flush())
    return false;

  if (zlib) {
    // The Adler-32, big-endian.
    unsigned expected = 0;

    for (int i = 0; i < 4; i++) {
      unsigned byte;

      if (!getBits(8, byte))
        return false;

      expected = expected << 8 | byte;
    }

    if (expected != adler)
      return fail("the checksum of the gzip data is wrong");

    return true;
  }

  // The CRC-32 and the size modulo 2^32, both little-endian.
  unsigned fields[2];

  for (unsigned &field : fields) {
    unsigned low, high;

    if (!getBits(16, low) || !getBits(16, high))
      return false;

    field = low | high << 16;
  }

  const unsigned expectedCrc = fields[0];
  const unsigned expectedSize = fields[1];

  if (expectedCrc != crc)
    return fail("the checksum of the gzip data is wrong");

  if (expectedSize != static_cast<uint32_t>(total))
    return fail("the size of the gzip data is wrong");

  return true;
}

bool Inflater::storedBlock() {
  alignToByte();
  unsigned length, complement;

  if (!getBits(16, length) || !getBits(16, complement))
    return false;

  if ((length ^ 0xffff) != complement)
    return fail("corrupt stored block in gzip data");

  // The bytes that are in the bit buffer come first.
  while (length != 0 && bitCount >= 8) {
    unsigned byte;

    if (!getBits(8, byte) || !makeRoom())
      return false;

    outputBuffer[outputPos++] = static_cast<uint8_t>(byte);
    length--;
  }

  while (length != 0) {
    if (inputPos == inputEnd && !pull())
      return fail("the gzip data ends too early");

    if (!makeRoom())
      return false;

    const size_t count =
        std::min<size_t>(std::min<size_t>(length, inputEnd - inputPos),
                         OutputSize - outputPos);
    memcpy(outputBuffer.data() + outputPos, inputBuffer.data() + inputPos,
           count);
    inputPos += count;
    outputPos += count;
    length -= static_cast<unsigned>(count);
  }

  return true;
}

bool Inflater::fixedTables() {
  if (!fixedBuilt) {
    uint8_t lengths[288 + 32];

    for (int i = 0; i < 288; i++)
      lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;

    for (int i = 0; i < 32; i++)
      lengths[288 + i] = 5;

    if (!fixedLiterals.build(lengths, 288, false) ||
        !fixedDistances.build(lengths + 288, 32, false))
      return false;

    fixedBuilt = true;
  }

  literalCode = &fixedLiterals;
  distanceCode = &fixedDistances;
  return true;
}

bool Inflater::dynamicTables() {
  unsigned literalCount, distanceCount, codeCount;

  if (!getBits(5, literalCount) || !getBits(5, distanceCount) ||
      !getBits(4, codeCount))
    return false;

  literalCount += 257;
  distanceCount += 1;
  codeCount += 4;

  if (literalCount > 286 || distanceCount > 30)
    return fail("too many codes in a block of gzip data");

  uint8_t codeLengths[19] = {0};

  for (unsigned i = 0; i < codeCount; i++) {
    unsigned length;

    if (!getBits(3, length))
      return false;

    codeLengths[LengthCodeOrder[i]] = static_cast<uint8_t>(length);
  }

  HuffmanTable lengthCode(CodeLengthBits);

  if (!lengthCode.build(codeLengths, 19, false))
    return fail("invalid code lengths in gzip data");

  uint8_t lengths[286 + 30];
  const unsigned count = literalCount + distanceCount;

  for (unsigned i = 0; i < count;) {
    unsigned symbol;

    if (!decodeSymbol(lengthCode, symbol))
      return false;

    if (symbol < 16) {
      lengths[i++] = static_cast<uint8_t>(symbol);
      continue;
    }

    unsigned repeat, value = 0;

    if (symbol == 16) {
      if (i == 0)
        return fail("invalid code lengths in gzip data");

      value = lengths[i - 1];

      if (!getBits(2, repeat))
        return false;

      repeat += 3;
    } else if (symbol == 17) {
      if (!getBits(3, repeat))
        return false;

      repeat += 3;
    } else {
      if (!getBits(7, repeat))
        return false;

      repeat += 11;
    }

    if (i + repeat > count)
      return fail("invalid code lengths in gzip data");

    while (repeat-- != 0)
      lengths[i++] = static_cast<uint8_t>(value);
  }

  // A block without the end-of-block code never ends.
  if (lengths[256] == 0)
    return fail("invalid Huffman code in gzip data");

  if (!literals.build(lengths, literalCount, true) ||
      !distances.build(lengths + literalCount, distanceCount, true))
    return fail("invalid Huffman code in gzip data");

  literalCode = &literals;
  distanceCode = &distances;
  return true;
}

bool Inflater::copyMatch(unsigned length, unsigned distance) {
  // Only the bytes of this member are history.
  if (distance > outputPos)
    return fail("a distance in gzip data reaches before the start");

  while (length != 0) {
    if (!makeRoom())
      return false;

    const size_t count = std::min<size_t>(length, OutputSize - outputPos);
    uint8_t *to = outputBuffer.data() + outputPos;
    const uint8_t *from = to - distance;

    if (distance >= count) {
      memcpy(to, from, count);
    } else {
      for (size_t i = 0; i < count; i++)
        to[i] = from[i];
    }

    outputPos += count;
    length -= static_cast<unsigned>(count);
  }

  return true;
}

bool Inflater::codedBlock() {
  for (;;) {
    unsigned symbol;

    if (!decodeSymbol(*literalCode, symbol))
      return false;

    if (symbol < 256) {
      if (!makeRoom())
        return false;

      outputBuffer[outputPos++] = static_cast<uint8_t>(symbol);
      continue;
    }

    if (symbol == 256)
      return true;

    symbol -= 257;

    if (symbol >= 29)
      return fail("invalid length code in gzip data");

    unsigned extra = 0, length = LengthBase[symbol];

    if (LengthExtra[symbol] != 0) {
      if (!getBits(LengthExtra[symbol], extra))
        return false;

      length += extra;
    }

    if (!decodeSymbol(*distanceCode, symbol))
      return false;

    if (symbol >= 30)
      return fail("invalid distance code in gzip data");

    unsigned distance = DistanceBase[symbol];

    if (DistanceExtra[symbol] != 0) {
      if (!getBits(DistanceExtra[symbol], extra))
        return false;

      distance += extra;
    }

    if (!copyMatch(length, distance))
      return false;
  }
}

bool Inflater::blocks() {
  for (;;) {
    unsigned last, type;
    lastBlock = bitPosition();

    if (!getBits(1, last) || !getBits(2, type))
      return false;

    bool good;

    if (type == 0) {
      good = storedBlock();
    } else if (type == 1) {
      good = fixedTables() && codedBlock();
    } else if (type == 2) {
      good = dynamicTables() && codedBlock();
    } else {
      return fail("corrupt block type in gzip data");
    }

    if (!good)
      return false;

    if (last)
      return true;
  }
}

bool Inflater::run(bool single, std::string &error) {
  bool good = true;

  for (bool first = true; good;) {
    // A zlib stream is one member.
    if (!first && zlib)
      break;

    // Another member follows if the next two bytes are the magic number; the
    // first member must be there.
    if (!first) {
      refill();

      if (single) {
        good = !bitCount || fail("data after the gzip member");
        break;
      }

      if (bitCount < 16 || (bitBuffer & 0xffff) != 0x8b1f)
        break;
    }

    first = false;
    outputPos = 0;
    written = 0;
    crc = 0;
    adler = 1;
    total = 0;
    good = header() && blocks() && trailer();
  }

  // A failed read can hide in the bytes that were looked at to see whether
  // another member follows: that is an error, not the end of the stream.
  if (good && inputFailed)
    good = false;

  if (!good)
    error = reason.empty() ? "cannot decode the gzip data" : reason;

  return good;
}

bool Inflater::raw(std::string &error) {
  outputPos = 0;
  written = 0;

  bool good = blocks() && flush();

  if (good) {
    alignToByte();
    refill();

    if (bitCount != 0)
      good = fail("data after the deflate stream");
    else if (inputFailed)
      good = false;
  }

  if (!good)
    error = reason.empty() ? "cannot decode the deflate data" : reason;

  return good;
}

bool Inflater::scan(uint64_t &lastHeader, uint64_t &end, std::string &error) {
  outputPos = 0;
  written = 0;

  if (!blocks()) {
    error = reason;
    return false;
  }

  lastHeader = lastBlock;
  end = bitPosition();
  return true;
}

class DiscardingSink : public Sink {
public:
  bool write(const uint8_t *, size_t) override { return true; }
};

class MemoryInput : public StreamInput {
public:
  MemoryInput(const uint8_t *data, size_t size) : data(data), left(size) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(capacity, left);
    memcpy(buffer, data, count);
    data += count;
    left -= count;
    return true;
  }

private:
  const uint8_t *data;
  size_t left;
};

// Turns the deflate stream 'block' into one that another can follow, as zlib's
// Z_SYNC_FLUSH does: the last block loses its final flag, and an empty stored
// block ends the stream on a byte boundary.
bool makeContinuable(std::vector<uint8_t> &block, std::string &error) {
  MemoryInput input(block.data(), block.size());
  DiscardingSink discard;
  Inflater inflater(input, discard, /*zlib=*/false);
  uint64_t lastHeader = 0, end = 0;

  if (!inflater.scan(lastHeader, end, error))
    return false;

  block[static_cast<size_t>(lastHeader / 8)] &=
      static_cast<uint8_t>(~(1u << (lastHeader % 8)));
  // BFINAL 0 and BTYPE 00 are zero bits, as is the padding behind them:
  // libdeflate fills the last byte of a stream with zeros.
  block.resize(static_cast<size_t>((end + 3 + 7) / 8), 0);
  static const uint8_t EmptyStored[4] = {0, 0, 0xff, 0xff};
  block.insert(block.end(), EmptyStored, EmptyStored + 4);
  return true;
}

} // unnamed namespace

DeflateStream::DeflateStream(int level, Sink &output)
    : output(output),
      compressor(level < 0 || level > GzipMaxLevel
                     ? nullptr
                     : libdeflate_alloc_compressor(level)),
      crc(0), total(0), compressed(0) {
  if (compressor == nullptr)
    failure = "invalid compression level or out of memory";

  input.reserve(GzipBlockSize);
}

DeflateStream::~DeflateStream() {
  libdeflate_free_compressor(
      static_cast<libdeflate_compressor *>(compressor));
}

bool DeflateStream::write(const uint8_t *data, size_t size) {
  while (failure.empty() && size != 0) {
    if (input.size() == GzipBlockSize && !compressBlock(/*last=*/false))
      return false;

    const size_t take = std::min(size, GzipBlockSize - input.size());
    input.insert(input.end(), data, data + take);
    data += take;
    size -= take;
  }

  return failure.empty();
}

bool DeflateStream::compressBlock(bool last) {
  libdeflate_compressor *encoder =
      static_cast<libdeflate_compressor *>(compressor);
  std::vector<uint8_t> block(
      libdeflate_deflate_compress_bound(encoder, input.size()));
  block.resize(libdeflate_deflate_compress(encoder, input.data(), input.size(),
                                           block.data(), block.size()));
  crc = libdeflate_crc32(crc, input.data(), input.size());
  total += input.size();
  input.clear();

  if (block.empty() || (!last && !makeContinuable(block, failure))) {
    if (failure.empty())
      failure = "cannot compress the data";

    return false;
  }

  if (!output.write(block.data(), block.size())) {
    failure = "cannot write the output";
    return false;
  }

  compressed += block.size();
  return true;
}

bool DeflateStream::finish(std::string &error) {
  if (failure.empty() && compressBlock(/*last=*/true))
    return true;

  error = failure;
  return false;
}

bool GzipStream::Framing::write(const uint8_t *data, size_t size) {
  if (!started) {
    static const uint8_t Header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};
    started = true;

    if (!output.write(Header, sizeof(Header)))
      return false;
  }

  return output.write(data, size);
}

GzipStream::GzipStream(int level, Sink &output)
    : framing(output),
      deflate(level < GzipMinLevel ? -1 : level, framing) {}

bool GzipStream::write(const uint8_t *data, size_t size) {
  return deflate.write(data, size);
}

bool GzipStream::finish(std::string &error) {
  if (!deflate.finish(error)) {
    if (error.compare(0, 7, "invalid") == 0)
      error = "invalid gzip compression level or out of memory";

    return false;
  }

  uint8_t trailer[8];

  for (int i = 0; i < 4; ++i) {
    trailer[i] = static_cast<uint8_t>(deflate.getCrc() >> (i * 8));
    trailer[4 + i] = static_cast<uint8_t>(deflate.getSize() >> (i * 8));
  }

  if (framing.output.write(trailer, sizeof(trailer)))
    return true;

  error = "cannot write the output";
  return false;
}

uint64_t gzipEncoderMemory(int level) {
  if (level < GzipMinLevel || level > GzipMaxLevel)
    return 0;

  if (level == 1)
    return 203u << 10;

  if (level <= 4)
    return 668u << 10;

  return level <= 9 ? 865u << 10 : 9013u << 10;
}

bool encodeGzipBlock(int level, const uint8_t *data, size_t size,
                     std::vector<uint8_t> &member, std::string &error) {
  member.clear();

  if (level < GzipMinLevel || level > GzipMaxLevel) {
    error = "invalid gzip compression level";
    return false;
  }

  libdeflate_compressor *compressor = libdeflate_alloc_compressor(level);

  if (compressor == nullptr) {
    error = "out of memory";
    return false;
  }

  member.resize(libdeflate_gzip_compress_bound(compressor, size));
  const size_t used =
      libdeflate_gzip_compress(compressor, data, size, member.data(),
                               member.size());
  libdeflate_free_compressor(compressor);

  if (used == 0) {
    member.clear();
    error = "gzip output buffer too small";
    return false;
  }

  member.resize(used);
  return true;
}

bool decodeGzipStream(GzipInput &input, Sink &output, std::string &error) {
  Inflater inflater(input, output, /*zlib=*/false);
  return inflater.run(/*single=*/false, error);
}

bool decodeDeflateStream(StreamInput &input, Sink &output,
                         std::string &error) {
  Inflater inflater(input, output, /*zlib=*/false);

  if (inflater.raw(error))
    return true;

  // The decoder shares its messages with gzip.
  for (size_t at = error.find("gzip"); at != std::string::npos;
       at = error.find("gzip", at))
    error.replace(at, 4, "deflate");

  return false;
}

bool decodeGzipMember(GzipInput &input, Sink &output, std::string &error) {
  Inflater inflater(input, output, /*zlib=*/false);
  return inflater.run(/*single=*/true, error);
}

bool decodeZlibStream(StreamInput &input, Sink &output, std::string &error) {
  Inflater inflater(input, output, /*zlib=*/true);

  if (inflater.run(/*single=*/false, error))
    return true;

  // The decoder shares its messages with gzip.
  for (size_t at = error.find("gzip"); at != std::string::npos;
       at = error.find("gzip", at))
    error.replace(at, 4, "zlib");

  return false;
}

} // namespace compress
