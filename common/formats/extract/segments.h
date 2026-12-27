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

#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_SEGMENTS_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_SEGMENTS_H

// The LargeSegmentedPayload of an installer package stores a file of 8 GiB or
// more as consecutive cpio entries of 1 GiB (the last one smaller) with the
// same name, mode, owner and time, each with an inode of its own. Apple's
// pkgutil joins them when it expands.

#include <cstdint>

#include "common/formats/extract/cpio-extraction.h"

namespace unpack {

const uint64_t SegmentSize = 1ull << 30;

// A feed that gives the entries of 'feed' with each run of segments of
// 'segmentSize' bytes as one entry of their total size, with the header of
// the first. Entries that do not follow the pattern stay as they are, so
// that a repeated name is still an error of the extraction. 'feed' runs one
// more time than the returned feed is called, on its first call.
CpioFeed joinSegments(const CpioFeed &feed,
                      uint64_t segmentSize = SegmentSize);

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_SEGMENTS_H
