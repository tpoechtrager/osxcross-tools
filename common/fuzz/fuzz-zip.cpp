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

// libFuzzer target for archive/zip-reader: the structure of the input, then
// the data of its entries. Errors in the input are fine; crashes, hangs and
// sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/zip-reader.h"

namespace {

// Takes what read() delivers and checks that it never exceeds the size.
class CountingSink : public compress::Sink {
public:
  explicit CountingSink(uint64_t size) : left(size) {}

  bool write(const uint8_t *, size_t count) override {
    if (count > left)
      __builtin_trap();

    left -= count;
    return true;
  }

private:
  uint64_t left;
};

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const archive::MemorySource source(data, size);
  archive::ZipLimits limits;
  limits.maxEntries = 1000;
  limits.maxDirectoryBytes = 1u << 20;
  archive::ZipReader reader;
  std::string error;

  if (!reader.open(source, limits, error))
    return 0;

  uint64_t budget = 4u << 20;

  for (const archive::ZipEntry &entry : reader.entries()) {
    if (entry.dataOffset > size || entry.compressedSize > size -
                                                              entry.dataOffset)
      __builtin_trap();

    if (entry.size > budget)
      continue;

    budget -= entry.size;
    CountingSink sink(entry.size);
    reader.read(entry, sink, error);
  }

  return 0;
}
