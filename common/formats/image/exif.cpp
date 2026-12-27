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

#include "common/formats/image/exif.h"

#include <cstring>

#include "common/base/util/bytes.h"

namespace image {

bool readExifOrientation(const uint8_t *data, size_t size,
                         uint16_t &orientation) {
  orientation = 1;

  if (size < 8 || (std::memcmp(data, "MM\0*", 4) != 0 &&
                   std::memcmp(data, "II*\0", 4) != 0))
    return false;

  const bool big = data[0] == 'M';
  const auto read16 = [&](size_t at) {
    return big ? util::readBE16(data + at) : util::readLE16(data + at);
  };
  const size_t directory =
      big ? util::readBE32(data + 4) : util::readLE32(data + 4);

  if (directory > size - 2)
    return false;

  const size_t count = read16(directory);

  if (count > (size - directory - 2) / 12)
    return false;

  for (size_t i = 0; i < count; ++i) {
    const size_t entry = directory + 2 + i * 12;

    if (read16(entry) == 0x112)
      orientation = read16(entry + 8);
  }

  return true;
}

} // namespace image
