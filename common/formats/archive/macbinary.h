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
// disk images come this way ("image.dmg.bin"). The position of the data fork
// is what a reader needs, which is where such a disk image is; the other
// fields of the header can be read for a listing.
//
// The header is recognized by its layout and the CRC-16 of its first 124
// bytes (CCITT, polynomial 0x1021, start value 0), so that a file that merely
// begins with a zero byte is not taken for one. MacBinary I has no CRC and is
// not recognized.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/source.h"

namespace archive {

const size_t MacBinaryHeaderSize = 128;

// The fields of the header that tell what the file is.
struct MacBinaryHeader {
  MacBinaryHeader()
      : finderFlags(0), dataLength(0), resourceLength(0), created(0),
        modified(0), secondaryLength(0), version(0), hasSignature(false) {}

  std::string name;     // the bytes as stored (Mac OS Roman), 1 to 63
  std::string type;     // the four bytes of the file type, as stored
  std::string creator;  // the four bytes of the creator, as stored
  uint16_t finderFlags; // the high byte of the header, then the low byte
  uint64_t dataLength;
  uint64_t resourceLength;
  uint32_t created;     // seconds since 1904-01-01, as stored
  uint32_t modified;
  uint16_t secondaryLength; // of a secondary header, mostly 0
  uint8_t version;      // 129 (MacBinary II) or 130 (MacBinary III)
  bool hasSignature;    // "mBIN" at offset 102, which MacBinary III has
};

// The seconds between 1904-01-01 and 1970-01-01, the zero points of the
// times of the header and of Unix.
const int64_t MacBinaryEpochOffset = 2082844800;

// Reads the header of 'file' if it is a valid MacBinary header (see above).
// The forks are not checked against the size of the file.
bool readMacBinaryHeader(const Source &file, MacBinaryHeader &header);

// If 'file' starts with a valid MacBinary header whose data fork is inside
// the file, sets its offset (128, or more after a secondary header) and
// length and returns true. A fork of length 0 is valid.
bool findMacBinaryDataFork(const Source &file, uint64_t &offset,
                           uint64_t &length);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_MACBINARY_H
