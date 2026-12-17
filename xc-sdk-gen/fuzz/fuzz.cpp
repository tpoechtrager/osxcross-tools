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

// libFuzzer targets for the parsers of xc-sdk-gen. Each target is built into
// a program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>. Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "compress/inflate.h"
#include "compress/xz.h"

namespace {

// Each target uses only some of the helpers.
#define FUZZ_UNUSED __attribute__((unused))

// The first byte of the input chooses the format and the sizes of the pieces
// in which the rest is decoded, so that the resumable parts are reached.
FUZZ_UNUSED void fuzzInflate(const uint8_t *data, size_t size) {
  if (size < 2)
    return;

  compress::Inflater inflater(data[0] & 1 ? compress::Inflater::ZLIB
                                          : compress::Inflater::RAW);
  size_t inChunk = 1 + (data[0] >> 1 & 15) * (data[0] >> 5 & 7 ? 37 : 1);
  size_t outChunk = 1 + (data[1] & 15) * (data[1] >> 4 ? 211 : 1);
  data += 2;
  size -= 2;
  std::vector<uint8_t> held;
  std::vector<uint8_t> out(outChunk);
  size_t pos = 0;
  bool wantInput = true;
  uint64_t total = 0;

  for (;;) {
    if (wantInput) {
      size_t take = std::min(inChunk, size - pos);
      held.insert(held.end(), data + pos, data + pos + take);
      pos += take;
    }

    size_t inSize = held.size();
    size_t outSize = outChunk;
    compress::Inflater::Status status =
        inflater.inflate(held.data(), inSize, out.data(), outSize);
    held.erase(held.begin(), held.begin() + inSize);
    total += outSize;

    if (status == compress::Inflater::DONE ||
        status == compress::Inflater::FAILED)
      return;

    wantInput = status == compress::Inflater::NEED_INPUT;

    // Stop at the end of the input, and before a stream that expands without
    // end (a match of 258 bytes takes a few bits).
    if ((wantInput && pos == size) || total > (64u << 20))
      return;
  }
}

FUZZ_UNUSED void fuzzXz(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out;
  std::string error;
  compress::decodeXz(data, size, out, 8u << 20, error, 64u << 20);
}

} // unnamed namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
#if defined(FUZZ_TARGET_INFLATE)
  fuzzInflate(data, size);
#elif defined(FUZZ_TARGET_XZ)
  fuzzXz(data, size);
#else
#error "no fuzz target selected"
#endif
  return 0;
}
