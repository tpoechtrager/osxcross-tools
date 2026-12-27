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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAME_TABLES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAME_TABLES_H

// The tables of hfs-names.cpp, written by scripts/make-hfs-name-tables.py.

#include <cstddef>
#include <cstdint>

namespace image {

// The canonical decomposition of 'code': 'length' units of HfsDecomposedUnits
// from 'offset'. Sorted by 'code'.
struct HfsDecomposition {
  uint16_t code;
  uint16_t offset;
  uint8_t length;
};

// Code points with the same canonical combining class, sorted.
struct HfsClassRange {
  uint32_t first;
  uint32_t last;
  uint8_t combiningClass;
};

// Every 'step'th code point from 'first' to 'last' folds to itself plus
// 'delta'. Sorted.
struct HfsFoldRange {
  uint16_t first;
  uint16_t last;
  int16_t delta;
  uint8_t step;
};

extern const uint16_t HfsDecomposedUnits[];
extern const HfsDecomposition HfsDecompositions[];
extern const size_t HfsDecompositionCount;
extern const HfsClassRange HfsClassRanges[];
extern const size_t HfsClassRangeCount;
extern const HfsFoldRange HfsFoldRanges[];
extern const size_t HfsFoldRangeCount;

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAME_TABLES_H
