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

// libFuzzer target for image/sparse (see fuzz.cpp for the others). The input
// is a .sparseimage. Errors in the input are fine; crashes, hangs and
// sanitizer reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/image/sparse.h"

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const archive::MemorySource file(data, size);
  image::SparseImage image;
  std::string error;

  if (!image.open(file, error)) {
    if (error.empty())
      __builtin_trap();

    return 0;
  }

  if (image.getStoredBandCount() > image.getBandCount() ||
      image.getStoredBandCount() > size / 4)
    __builtin_trap();

  // The start, the end, across the first band boundary and further in.
  uint8_t buffer[1024];
  const uint64_t disk = image.size();
  const uint64_t band = image.getBandSize();
  const uint64_t offsets[] = {
      0, disk - std::min<uint64_t>(disk, 700),
      std::min(disk, band - std::min<uint64_t>(band, 3)),
      std::min(disk, 3 * band + 5)};

  for (uint64_t offset : offsets) {
    const size_t length = static_cast<size_t>(
        std::min<uint64_t>(sizeof(buffer), disk - offset));

    if (!image.read(offset, buffer, length, error))
      __builtin_trap();
  }

  return 0;
}
