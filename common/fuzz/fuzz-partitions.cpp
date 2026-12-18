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

// libFuzzer target for image/partitions (see fuzz.cpp for the others). The
// input is the start of a disk. Errors in the input are fine; crashes, hangs
// and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/partitions.h"

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  // The disk is as large as the input says in its first bytes, up to a few
  // GB, so that tables that name places beyond the data are read as a disk
  // that is larger than what was given: a source of the data followed by
  // zeros is not needed, as reads past the end fail and the reader must
  // cope with that.
  archive::MemorySource disk(data, size);
  std::vector<image::Partition> partitions;
  std::string error;

  if (!image::readPartitions(disk, partitions, error)) {
    if (error.empty())
      __builtin_trap();

    return 0;
  }

  for (const image::Partition &partition : partitions) {
    if (partition.scheme.empty() || partition.offset > size ||
        partition.size > (1ull << 62))
      __builtin_trap();
  }

  if (partitions.empty())
    __builtin_trap();

  return 0;
}
