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
const size_t OffsetName = 2;
const size_t OffsetType = 65;
const size_t OffsetCreator = 69;
const size_t OffsetFlagsHigh = 73;
const size_t OffsetZero74 = 74;
const size_t OffsetZero82 = 82;
const size_t OffsetDataLength = 83;
const size_t OffsetResourceLength = 87;
const size_t OffsetCreated = 91;
const size_t OffsetModified = 95;
const size_t OffsetFlagsLow = 101;
const size_t OffsetSignature = 102;
const size_t OffsetSecondaryLength = 120;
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

bool readMacBinaryHeader(const Source &file, MacBinaryHeader &result) {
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

  MacBinaryHeader fields;
  fields.name.assign(reinterpret_cast<const char *>(header + OffsetName),
                     header[OffsetNameLength]);
  fields.type.assign(reinterpret_cast<const char *>(header + OffsetType), 4);
  fields.creator.assign(reinterpret_cast<const char *>(header + OffsetCreator),
                        4);
  fields.finderFlags = static_cast<uint16_t>(
      (header[OffsetFlagsHigh] << 8) | header[OffsetFlagsLow]);
  fields.dataLength = util::readBE32(header + OffsetDataLength);
  fields.resourceLength = util::readBE32(header + OffsetResourceLength);
  fields.created = util::readBE32(header + OffsetCreated);
  fields.modified = util::readBE32(header + OffsetModified);
  fields.secondaryLength = util::readBE16(header + OffsetSecondaryLength);
  fields.version = header[OffsetVersion];
  fields.hasSignature = header[OffsetSignature] == 'm' &&
                        header[OffsetSignature + 1] == 'B' &&
                        header[OffsetSignature + 2] == 'I' &&
                        header[OffsetSignature + 3] == 'N';
  result = fields;
  return true;
}

bool findMacBinaryDataFork(const Source &file, uint64_t &offset,
                           uint64_t &length) {
  MacBinaryHeader header;

  if (!readMacBinaryHeader(file, header))
    return false;

  // The data fork follows the secondary header, which is padded to a
  // multiple of 128 bytes.
  const uint64_t start =
      MacBinaryHeaderSize + (header.secondaryLength + 127u) / 128 * 128;

  if (start > file.size())
    return false;

  // The resource fork is not used, so it may be cut off; the data fork may
  // not.
  if (header.dataLength > file.size() - start)
    return false;

  offset = start;
  length = header.dataLength;
  return true;
}

} // namespace archive
