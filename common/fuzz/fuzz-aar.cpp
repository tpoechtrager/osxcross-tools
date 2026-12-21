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

// libFuzzer target for archive/aar (see fuzz.cpp for the others). Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/aar.h"

namespace {

// Reads and skips entries by turns; checks that the data adds up.
class FuzzAarHandler : public archive::AarHandler {
public:
  FuzzAarHandler() : count(0), received(0), reading(false) {}

  Action entry(const archive::AarEntry &entry) override {
    // Only the record of the root directory has an empty path (aar.h).
    if (entry.dataOffset < entry.headerOffset + 6 ||
        (entry.path.empty() && entry.type != 'D'))
      __builtin_trap();

    reading = (count++ & 1) == 0;
    received = 0;
    return reading ? READ_DATA : SKIP_DATA;
  }

  bool data(const archive::AarEntry &, const uint8_t *, size_t size) override {
    if (!reading || size == 0)
      __builtin_trap();

    received += size;
    return true;
  }

  bool entryEnd(const archive::AarEntry &entry) override {
    if (received != (reading ? entry.size : 0))
      __builtin_trap();

    return true;
  }

  size_t count;
  uint64_t received;
  bool reading;
};

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1)
    return 0;

  // The first byte chooses the size of the pieces, and the start offset.
  size_t piece = 1 + (data[0] & 0x7f) * ((data[0] >> 7) ? 29 : 1);
  uint64_t start = (data[0] & 1) ? 0 : 8;
  data++;
  size--;
  FuzzAarHandler handler;
  archive::AarReader reader(handler);
  reader.start(start);
  std::string error;

  for (size_t pos = 0; pos < size;) {
    size_t step = std::min(piece, size - pos);

    if (!reader.feed(data + pos, step, error))
      return 0;

    pos += step;

    if (reader.offset() != start + pos)
      __builtin_trap();
  }

  reader.finish(error);
  return 0;
}
