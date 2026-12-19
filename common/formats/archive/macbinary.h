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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_MACBINARY_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_MACBINARY_H

// MacBinary II and III: a 128-byte header, the data fork (padded to a
// multiple of 128 bytes), and then the resource fork. Old Mac downloads of
// disk images come this way ("image.dmg.bin"). Only the position of the data
// fork is needed, which is where such a disk image is.
//
// The header is recognized by its layout and the CRC-16 of its first 124
// bytes (CCITT, polynomial 0x1021, start value 0), so that a file that merely
// begins with a zero byte is not taken for one. MacBinary I has no CRC and is
// not recognized.

#include <cstddef>
#include <cstdint>

#include "common/formats/archive/source.h"

namespace archive {

const size_t MacBinaryHeaderSize = 128;

// If 'file' starts with a valid MacBinary header whose data fork is inside
// the file, sets its offset (always 128) and length and returns true. A fork
// of length 0 is valid.
bool findMacBinaryDataFork(const Source &file, uint64_t &offset,
                           uint64_t &length);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_MACBINARY_H
