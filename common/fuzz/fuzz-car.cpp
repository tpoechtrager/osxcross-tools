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

// libFuzzer target for image/car-reader (see fuzz.cpp for the others). Errors
// in the input are fine; crashes, hangs and sanitizer reports are not.
//
// The first byte:
//
//   bits 0, 1  the profile of a small catalog (3 is the same as 2)
//   bit 7      the rest is a catalog and not a list of changes
//
// A change of the small catalog is the offset (little-endian, 24 bits), the
// number of bytes minus 1 (the lower 4 bits) and the bytes.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/car-reader.h"
#include "common/tests/harness/car-sample.h"

namespace {

void require(bool condition) {
  if (!condition)
    std::abort();
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (!size)
    return 0;

  const bool isFile = (data[0] & 0x80) != 0;
  util::Bytes bytes;
  if (isFile) {
    bytes.assign(data + 1, data + size);
  } else {
    static const util::Bytes Samples[] = {
        harness::makeCarSample(image::CAR_MACOS),
        harness::makeCarSample(image::CAR_IOS),
        harness::makeCarSample(image::CAR_CATALYST)};
    const unsigned profile = data[0] & 3;
    bytes = Samples[profile < 3 ? profile : 2];
    for (size_t at = 1; at + 4 < size;) {
      const size_t offset = util::readLE16(data + at) | size_t(data[at + 2])
                                                            << 16;
      const size_t count = (data[at + 3] & 15) + 1;
      at += 4;
      for (size_t i = 0; i < count && at < size; ++i)
        bytes[(offset + i) % bytes.size()] = data[at++];
    }
  }

  const archive::MemorySource source(bytes);
  image::CarReader reader(source);
  std::string error, text;
  const bool valid = reader.open(error) && image::dumpCar(reader, text, error);
  require(valid ? !text.empty() : !error.empty());
  // The catalog without changes.
  require(valid || isFile || size > 1);
  return 0;
}
