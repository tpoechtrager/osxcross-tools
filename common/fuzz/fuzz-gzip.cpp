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

// libFuzzer target for compress/gzip (see fuzz.cpp for the others). Errors
// in the input are fine; crashes, hangs, sanitizer reports and the
// differences below are not.
//
// The first byte selects the size of the pieces that the decoder gets
// (bit 7: pieces of 509 times as many bytes). The rest is the stream, with
// one exception: if it starts with a zero byte, which no gzip stream does,
// it is a recipe for a valid stream:
//
//   0x00, level, blocks, flags, data...
//
// 'data' is compressed into members of at most 1 + blocks * 257 bytes with
// libdeflate (an encoder that does not share code with the decoder), and
// then it is decoded.
//
// What is checked, for every input:
//
//  - the decoder gives the same result with every size of pieces (success or
//    failure, and the bytes if it succeeds);
//  - a failure has a reason;
//  - where decodeGzipStream() and the reference decoder (libdeflate, through
//    decodeGzipReference()) both succeed, they give the same bytes. They do
//    not have to agree on arbitrary damaged input: libdeflate accepts a few
//    things that the stream decoder refuses (see gzip.h);
//
// and for the recipes, that both decoders accept the stream and give the
// data back, also with bytes that are not gzip after the members, and that
// a stream of one member that is cut off is refused.
//
// At most 8 MiB of output are taken, so that a stream that expands a lot
// ends early; the comparison is left out when the reference reaches the
// limit.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/compress/gzip.h"
#include "common/formats/compress/gzip-reference.h"

namespace {

const size_t OutputLimit = 8u << 20;
const size_t MaxRecipeData = 1u << 20;

// Collects up to OutputLimit bytes and refuses more.
class LimitedSink : public compress::Sink {
public:
  bool write(const uint8_t *data, size_t size) override {
    if (size > OutputLimit - bytes.size())
      return false;

    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  std::vector<uint8_t> bytes;
};

class PieceInput : public compress::GzipInput {
public:
  PieceInput(const uint8_t *data, size_t size, size_t piece)
      : data(data), size(size), piece(piece), pos(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(std::min(piece, capacity), size - pos);
    std::copy(data + pos, data + pos + count, buffer);
    pos += count;
    return true;
  }

private:
  const uint8_t *data;
  size_t size;
  size_t piece;
  size_t pos;
};

struct Decoded {
  Decoded() : ok(false) {}

  bool ok;
  std::vector<uint8_t> bytes;
  std::string error;
};

Decoded decodeIn(const uint8_t *data, size_t size, size_t piece) {
  Decoded result;
  PieceInput input(data, size, piece);
  LimitedSink sink;
  result.ok = compress::decodeGzipStream(input, sink, result.error);
  result.bytes.swap(sink.bytes);

  // A failure must say why.
  if (!result.ok && result.error.empty())
    __builtin_trap();

  return result;
}

// Both piece sizes must agree.
Decoded decodeChecked(const uint8_t *data, size_t size, size_t piece) {
  Decoded result = decodeIn(data, size, piece);
  const Decoded other = decodeIn(data, size, piece == 1 ? 65536 : 1);

  if (result.ok != other.ok || (result.ok && result.bytes != other.bytes))
    __builtin_trap();

  return result;
}

// The members of the data in blocks, then bytes that are not gzip.
std::vector<uint8_t> makeStream(const uint8_t *data, size_t size, int level,
                                size_t block, bool junk) {
  std::vector<uint8_t> stream;

  for (size_t pos = 0; pos < size || pos == 0; pos += block) {
    std::vector<uint8_t> member;
    std::string error;

    if (!compress::encodeGzipBlock(level, data + pos,
                                   std::min(block, size - pos), member, error))
      __builtin_trap();

    stream.insert(stream.end(), member.begin(), member.end());

    if (size == 0)
      break;
  }

  if (junk)
    stream.insert(stream.end(), {'j', 'u', 'n', 'k'});

  return stream;
}

void checkRecipe(const uint8_t *data, size_t size, size_t piece) {
  if (size < 3)
    return;

  const int level = compress::GzipMinLevel +
                    data[0] % (compress::GzipMaxLevel -
                               compress::GzipMinLevel + 1);
  const size_t block = 1 + data[1] * size_t(257);
  const bool junk = (data[2] & 1) != 0;
  const uint8_t *plain = data + 3;
  const size_t plainSize = std::min(size - 3, MaxRecipeData);
  const std::vector<uint8_t> stream =
      makeStream(plain, plainSize, level, block, junk);
  const std::vector<uint8_t> expected(plain, plain + plainSize);

  const Decoded streamed = decodeChecked(stream.data(), stream.size(), piece);

  if (!streamed.ok || streamed.bytes != expected)
    __builtin_trap();

  std::vector<uint8_t> reference;
  std::string error;

  if (compress::decodeGzipReference(stream.data(), stream.size(), OutputLimit,
                                    reference, error) !=
          compress::GZIP_REFERENCE_OK ||
      reference != expected)
    __builtin_trap();

  // One member that is cut off anywhere is an error.
  if (!junk && plainSize <= block) {
    const size_t cut = (data[2] >> 1) * size_t(7919) % stream.size();

    if (decodeChecked(stream.data(), cut, piece).ok)
      __builtin_trap();
  }
}

void checkArbitrary(const uint8_t *data, size_t size, size_t piece) {
  const Decoded streamed = decodeChecked(data, size, piece);
  std::vector<uint8_t> reference;
  std::string error;
  const compress::GzipReferenceResult result =
      compress::decodeGzipReference(data, size, OutputLimit, reference, error);

  if (streamed.ok && result == compress::GZIP_REFERENCE_OK &&
      streamed.bytes != reference)
    __builtin_trap();
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1)
    return 0;

  const size_t piece = 1 + (data[0] & 0x7f) * ((data[0] >> 7) ? 509 : 1);
  data++;
  size--;

  if (size >= 1 && data[0] == 0)
    checkRecipe(data + 1, size - 1, piece);
  else
    checkArbitrary(data, size, piece);

  return 0;
}
