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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAME_TABLES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAME_TABLES_H

// The tables of names.cpp, written by ../scripts/gen-apfs-name-tables.py.

#include <cstddef>
#include <cstdint>

namespace image {
namespace apfs {

// 'code' maps to 'length' code points of the data array from 'offset'. Sorted
// by 'code'.
struct ApfsMapping {
  uint32_t code;
  uint16_t offset;
  uint8_t length;
};

struct ApfsRange {
  uint32_t first;
  uint32_t last;
};

// Code points with the same canonical combining class, sorted.
struct ApfsClassRange {
  uint32_t first;
  uint32_t last;
  uint8_t combiningClass;
};

// The full canonical decompositions, without the Hangul syllables.
extern const uint32_t ApfsDecompositionData[];
extern const ApfsMapping ApfsDecompositions[];
extern const size_t ApfsDecompositionCount;
// The full case folding.
extern const uint32_t ApfsFoldingData[];
extern const ApfsMapping ApfsFoldings[];
extern const size_t ApfsFoldingCount;
extern const ApfsClassRange ApfsClassRanges[];
extern const size_t ApfsClassRangeCount;
// The assigned code points, sorted ranges.
extern const ApfsRange ApfsAssignedRanges[];
extern const size_t ApfsAssignedRangeCount;

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAME_TABLES_H
