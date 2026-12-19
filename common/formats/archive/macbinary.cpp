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

#include "common/formats/archive/macbinary.h"

#include "common/base/util/bytes.h"

namespace archive {

namespace {

// Offsets in the header.
const size_t OffsetNameLength = 1;
const size_t OffsetZero74 = 74;
const size_t OffsetZero82 = 82;
const size_t OffsetDataLength = 83;
const size_t OffsetVersion = 122;
const size_t OffsetMinVersion = 123;
const size_t OffsetCrc = 124;

uint16_t crc16(const uint8_t *data, size_t size) {
  uint16_t crc = 0;

  for (size_t i = 0; i < size; i++) {
    crc = static_cast<uint16_t>(crc ^ (data[i] << 8));

    for (int bit = 0; bit < 8; bit++)
      crc = static_cast<uint16_t>(crc & 0x8000 ? (crc << 1) ^ 0x1021
                                               : crc << 1);
  }

  return crc;
}

} // unnamed namespace

bool findMacBinaryDataFork(const Source &file, uint64_t &offset,
                           uint64_t &length) {
  uint8_t header[MacBinaryHeaderSize];
  std::string ignored;

  if (file.size() < MacBinaryHeaderSize ||
      !file.read(0, header, sizeof(header), ignored))
    return false;

  // MacBinary II (version 129) and III (130) need a reader of version 129.
  if (header[0] != 0 || header[OffsetNameLength] == 0 ||
      header[OffsetNameLength] > 63 || header[OffsetZero74] != 0 ||
      header[OffsetZero82] != 0 ||
      (header[OffsetVersion] != 129 && header[OffsetVersion] != 130) ||
      header[OffsetMinVersion] != 129 ||
      util::readBE16(header + OffsetCrc) != crc16(header, OffsetCrc))
    return false;

  const uint64_t dataLength = util::readBE32(header + OffsetDataLength);
  const uint64_t available = file.size() - MacBinaryHeaderSize;

  // The resource fork is not used, so it may be cut off; the data fork may
  // not.
  if (dataLength > available)
    return false;

  offset = MacBinaryHeaderSize;
  length = dataLength;
  return true;
}

} // namespace archive
