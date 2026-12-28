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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_DETECT_DETECT_H
#define XC_UNPACK_DETECT_DETECT_H

// Which format a file has.
//
// The order of the tests (the first that matches wins):
//
//   1. MacBinary: a 128-byte header with a valid layout and CRC-16 at the
//      start. It comes first because a MacBinary file that has no resource
//      fork ends with the trailer of the disk image inside it.
//   2. UDIF: the trailer "koly" in the last 512 bytes. It comes before the
//      magic numbers because the first bytes of a disk image are
//      compressed data, which may look like bzip2 or gzip.
//   3. An APFS container without a disk image around it: "NXSB" at offset 32
//      and a valid checksum of the block. It comes before the magic numbers,
//      whose bytes the checksum at the start can look like.
//   4. The magic number at the start: "xar!" (an Xcode .xip if the stored
//      member Content starts with "pbzx", an installer package if the table
//      of contents has a member Distribution or Payload, see isPackage()),
//      "pbzx", "AEA1", "AA01", the
//      cpio magics (070707, 070701, 070702), gzip (1f 8b), xz and bzip2.
//      A file that none of these matches but has "NXSB" at offset 32 is a
//      damaged APFS container.
//   5. A gzip, xz or bzip2 file is a compressed cpio archive if its decoded
//      bytes start with a cpio magic, else a plain stream.
//   6. A raw disk without a container, such as a UDRW image: a partition
//      table (GPT, Apple partition map, or an MBR with an HFS+ partition) or
//      the header of an HFS or HFS+ volume. It comes last, so that it takes
//      no file from the other formats.
//
// A file that none of these matches is UNKNOWN. A file that matches but is
// damaged inside is detected as its format, and the commands report the
// damage.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace detect {

enum Format {
  UNKNOWN_FORMAT,
  XAR,
  XIP,
  PBZX,
  AEA,
  AAR,
  CPIO,
  GZIP,
  GZIP_CPIO,
  MACBINARY,
  UDIF,
  SPARSE,
  XZ,
  BZIP2,
  XZ_CPIO,
  BZIP2_CPIO,
  PKG,
  APFS,
  DISK
};

enum Compression { COMPRESSION_GZIP, COMPRESSION_XZ, COMPRESSION_BZIP2 };

// The name that --format takes and the messages use ("gzip-cpio").
const char *formatName(Format format);

// A longer description ("XAR archive").
const char *formatTitle(Format format);

// False if the name is not one of the formats.
bool parseFormatName(const std::string &name, Format &format);

// The names of all formats, separated by commas, for the usage text.
std::string formatNames();

// True if the 6 bytes are the magic of a cpio archive (070707, 070701 or
// 070702).
bool isCpioMagic(const uint8_t *bytes);

// True if a XAR table of contents is that of an installer package: it has
// the file Distribution or Payload at the top level (a product archive or a
// flat component package), or a file Payload in a top level directory whose
// name ends with ".pkg" (a component of a product archive). A file
// LargeSegmentedPayload counts like Payload. 'paths' are the paths of the
// files of the table.
bool isPackage(const std::vector<std::string> &paths);

// The first bytes of the decoded gzip, xz or bzip2 stream (at most 'size');
// 'count' is how many were produced. False if the stream cannot be decoded
// that far; the reason is then in 'error' if it is not null.
bool decodedHead(const archive::Source &source, Compression compression,
                 uint8_t *head, size_t size, size_t &count,
                 std::string *error = nullptr);

Format detectFormat(const archive::Source &source);

} // namespace detect

#endif // XC_UNPACK_DETECT_DETECT_H
