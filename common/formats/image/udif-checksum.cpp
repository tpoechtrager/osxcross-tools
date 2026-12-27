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

#include "common/formats/image/udif-checksum.h"

#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"

namespace image {

uint32_t getMasterChecksum(const std::vector<uint32_t> &tables) {
  std::vector<uint8_t> bytes;

  for (uint32_t checksum : tables)
    util::appendBE32(bytes, checksum);

  return compress::crc32(0, bytes.data(), bytes.size());
}

} // namespace image
