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

#ifndef OSXCROSS_COMMON_FUZZ_MACBINARY_CRC_H
#define OSXCROSS_COMMON_FUZZ_MACBINARY_CRC_H

// The checksum of a MacBinary header, which the fuzzer cannot compute by
// mutation. Used by the targets macbinary and known.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "common/formats/archive/macbinary.h"

namespace fuzz {

// The CRC-16 (CCITT) of the first 124 bytes of a header.
inline uint16_t macBinaryCrc(const uint8_t *header) {
  uint16_t crc = 0;

  for (size_t i = 0; i < 124; ++i) {
    crc = static_cast<uint16_t>(crc ^ (header[i] << 8));

    for (int bit = 0; bit < 8; ++bit)
      crc = static_cast<uint16_t>(crc & 0x8000 ? (crc << 1) ^ 0x1021
                                               : crc << 1);
  }

  return crc;
}

// A copy of the input with the checksum in the header made right; the input
// itself if it is shorter than a header.
inline std::vector<uint8_t> withMacBinaryCrc(const uint8_t *data,
                                             size_t size) {
  std::vector<uint8_t> fixed(data, data + size);

  if (size >= archive::MacBinaryHeaderSize) {
    const uint16_t crc = macBinaryCrc(fixed.data());
    fixed[124] = static_cast<uint8_t>(crc >> 8);
    fixed[125] = static_cast<uint8_t>(crc);
  }

  return fixed;
}

} // namespace fuzz

#endif // OSXCROSS_COMMON_FUZZ_MACBINARY_CRC_H
