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

// libFuzzer target for archive/aea (see fuzz.cpp for the others). Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/aea.h"
#include "common/formats/archive/source.h"

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;
  std::string error;

  std::string signature;
  archive::listAeaSegments(source, info, segments, error, &signature);

  if (!archive::listAeaSegments(source, info, segments, error))
    return 0;

  uint64_t start = 0;

  for (const archive::AeaSegment &segment : segments) {
    if (segment.start != start ||
        segment.offset + segment.storedSize > size ||
        segment.size > info.segmentSize)
      __builtin_trap();

    start += segment.size;

    // Segments of up to 4 MiB are decoded, so that the fuzzer does not ask
    // for gigabytes.
    if (segment.size > (4u << 20))
      continue;

    std::vector<uint8_t> out(static_cast<size_t>(segment.size));
    archive::decodeAeaSegment(segment, data + segment.offset, out.data(),
                              (segment.start & 1) == 0, error);
  }

  if (start != info.payloadSize)
    __builtin_trap();

  return 0;
}
