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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_CHECKSUM_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_CHECKSUM_H

// The CRC-32 checksums of a UDIF image. Each block table has the one of its
// decoded bytes, without those of its "ignore" blocks, in the order of the
// sectors. The one of the image (the master checksum) is that of the
// checksums of the tables, big-endian and in the order of the property list.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/udif.h"

namespace image {

uint32_t getMasterChecksum(const std::vector<uint32_t> &tables);

enum ChecksumResult {
  CHECKSUM_VALID,
  CHECKSUM_INVALID,
  // The file of the image cannot be read.
  CHECKSUM_UNREADABLE,
  // The image cannot be checked: it has a checksum of another type.
  CHECKSUM_UNSUPPORTED,
  // Parts have no checksum and the data fork has none either. The ones that
  // there are were checked and are right.
  CHECKSUM_MISSING
};

// Checks the checksums of an image, those of the tables, the one of the image
// and that of the data fork, if it has one. Blocks are decoded by 'threads'
// threads. 'file' is the one that 'image' was opened with. A block that
// cannot be decoded makes the image invalid. 'error' says why for such a
// block, for an image that cannot be read or checked and for one with parts
// without a checksum.
ChecksumResult verifyUdif(const archive::Source &file, const UdifImage &image,
                          unsigned threads, std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_CHECKSUM_H
