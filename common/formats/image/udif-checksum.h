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
#include <vector>

namespace image {

uint32_t getMasterChecksum(const std::vector<uint32_t> &tables);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_CHECKSUM_H
