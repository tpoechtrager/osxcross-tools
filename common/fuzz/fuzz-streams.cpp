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

// libFuzzer target for the stream decoders of compress/ that XAR members and
// the tools use: decodeZlibStream(), decodeBzip2Stream() and
// decodeXzStream() (see fuzz.cpp for the other targets). Errors in the input
// are fine; crashes, hangs, sanitizer reports and the differences below are
// not.
//
// The first byte selects the decoder (bits 0-1: zlib, bzip2, xz, .lzma) and
// the size of the pieces of input (bits 2-7: pieces of 1 + n * 61 bytes).
// The rest is the stream.
//
// What is checked:
//
//  - the stream decoder gives the same result with these pieces and with
//    pieces of 1 byte (success or failure, and the bytes if it succeeds);
//  - a failure has a reason;
//  - where the stream decoder and the decoder of a whole buffer
//    (decodeZlib(), decodeBzip2(), decodeXz()) both succeed, they give the
//    same bytes. They do not have to agree on damaged input: libdeflate,
//    which decodeZlib() uses, accepts a few streams that the stream decoder
//    refuses (see zlib.h).
//
// At most 8 MiB of output are taken, so that a stream that expands a lot
// ends early; the comparisons are left out when a decoder reaches the limit.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"

namespace {

const size_t OutputLimit = 8u << 20;
// The xz and .lzma streams may ask for at most this much memory. A stream
// declares its dictionary, which liblzma allocates whole, so the default
// limit of 512 MiB lets mutated headers make each run slow.
const uint64_t XzMemoryLimit = 16u << 20;

enum Codec { ZLIB_CODEC, BZIP2_CODEC, XZ_CODEC, LZMA_CODEC };

// Collects up to OutputLimit bytes and refuses more.
class LimitedSink : public compress::Sink {
public:
  LimitedSink() : full(false) {}

  bool write(const uint8_t *data, size_t size) override {
    // A decoder hands over at most 64 KiB at a time (see the headers).
    if (size > (64u << 10))
      __builtin_trap();

    if (full || size > OutputLimit - bytes.size()) {
      full = true;
      return false;
    }

    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  std::vector<uint8_t> bytes;
  bool full;
};

class PieceInput : public compress::StreamInput {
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
  Decoded() : ok(false), full(false) {}

  bool ok;
  bool full; // the output reached OutputLimit
  std::vector<uint8_t> bytes;
};

Decoded decodeStream(Codec codec, const uint8_t *data, size_t size,
                     size_t piece) {
  PieceInput input(data, size, piece);
  LimitedSink sink;
  std::string error;
  Decoded result;

  switch (codec) {
  case ZLIB_CODEC:
    result.ok = compress::decodeZlibStream(input, sink, error);
    break;
  case BZIP2_CODEC:
    result.ok = compress::decodeBzip2Stream(input, sink, error);
    break;
  case XZ_CODEC:
    result.ok = compress::decodeXzStream(input, sink, error,
                                         /*allowLzma=*/false, XzMemoryLimit);
    break;
  case LZMA_CODEC:
    result.ok = compress::decodeXzStream(input, sink, error,
                                         /*allowLzma=*/true, XzMemoryLimit);
    break;
  }

  if (!result.ok && error.empty())
    __builtin_trap();

  result.full = sink.full;
  result.bytes.swap(sink.bytes);
  return result;
}

// The decoder of a whole buffer; false if it fails or the output does not
// fit into OutputLimit.
bool decodeWhole(Codec codec, const uint8_t *data, size_t size,
                 std::vector<uint8_t> &result) {
  // One buffer for all inputs: clearing 8 MiB for each would be most of the
  // time of a run.
  static std::vector<uint8_t> out(OutputLimit);
  size_t written = 0;
  std::string error;
  bool ok = false;

  switch (codec) {
  case ZLIB_CODEC:
    ok = compress::decodeZlib(data, size, out.data(), out.size(), written,
                              error) == compress::ZLIB_OK;
    break;
  case BZIP2_CODEC:
    ok = compress::decodeBzip2(data, size, out.data(), out.size(), written,
                               error);
    break;
  case XZ_CODEC:
    ok = compress::decodeXz(data, size, out.data(), out.size(), written,
                            error, XzMemoryLimit);
    break;
  case LZMA_CODEC:
    break;
  }

  if (written > out.size() || (!ok && error.empty() && codec != LZMA_CODEC))
    __builtin_trap();

  result.assign(out.begin(), out.begin() + static_cast<ptrdiff_t>(written));
  return ok;
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1)
    return 0;

  const Codec codec = static_cast<Codec>(data[0] & 3);
  const size_t piece = 1 + (data[0] >> 2) * size_t(61);
  data++;
  size--;

  const Decoded streamed = decodeStream(codec, data, size, piece);
  const Decoded bytewise = decodeStream(codec, data, size, 1);

  if (!streamed.full && !bytewise.full &&
      (streamed.ok != bytewise.ok ||
       (streamed.ok && streamed.bytes != bytewise.bytes)))
    __builtin_trap();

  std::vector<uint8_t> whole;

  if (streamed.ok && decodeWhole(codec, data, size, whole) &&
      whole != streamed.bytes)
    __builtin_trap();

  return 0;
}
