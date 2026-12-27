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

#include "common/base/udif/trailer.h"

#include <cstring>

#include "common/base/util/bytes.h"

namespace udif {

bool hasMagic(const uint8_t *trailer) {
  return util::readBE32(trailer) == Magic;
}

uint32_t getVersion(const uint8_t *trailer) {
  return util::readBE32(trailer + VersionField);
}

uint64_t getDataForkOffset(const uint8_t *trailer) {
  return util::readBE64(trailer + DataForkOffsetField);
}

uint64_t getDataForkLength(const uint8_t *trailer) {
  return util::readBE64(trailer + DataForkLengthField);
}

uint32_t getSegmentNumber(const uint8_t *trailer) {
  return util::readBE32(trailer + SegmentNumberField);
}

uint32_t getSegmentCount(const uint8_t *trailer) {
  return util::readBE32(trailer + SegmentCountField);
}

uint64_t getXmlOffset(const uint8_t *trailer) {
  return util::readBE64(trailer + XmlOffsetField);
}

uint64_t getXmlLength(const uint8_t *trailer) {
  return util::readBE64(trailer + XmlLengthField);
}

uint64_t getSignatureOffset(const uint8_t *trailer) {
  return util::readBE64(trailer + SignatureOffsetField);
}

uint64_t getSignatureLength(const uint8_t *trailer) {
  return util::readBE64(trailer + SignatureLengthField);
}

void setSignatureOffset(uint8_t *trailer, uint64_t offset) {
  util::writeBE64(trailer + SignatureOffsetField, offset);
}

void setSignatureLength(uint8_t *trailer, uint64_t length) {
  util::writeBE64(trailer + SignatureLengthField, length);
}

void initialize(uint8_t *trailer) {
  memset(trailer, 0, TrailerSize);
  util::writeBE32(trailer, Magic);
  util::writeBE32(trailer + VersionField, 4);
  util::writeBE32(trailer + HeaderSizeField, TrailerSize);
  util::writeBE32(trailer + FlagsField, 1);
}

void setDataForkOffset(uint8_t *trailer, uint64_t offset) {
  util::writeBE64(trailer + DataForkOffsetField, offset);
}

void setDataForkLength(uint8_t *trailer, uint64_t length) {
  util::writeBE64(trailer + DataForkLengthField, length);
}

void setXmlOffset(uint8_t *trailer, uint64_t offset) {
  util::writeBE64(trailer + XmlOffsetField, offset);
}

void setXmlLength(uint8_t *trailer, uint64_t length) {
  util::writeBE64(trailer + XmlLengthField, length);
}

void setImageVariant(uint8_t *trailer, uint32_t variant) {
  util::writeBE32(trailer + ImageVariantField, variant);
}

void setSectorCount(uint8_t *trailer, uint64_t sectors) {
  util::writeBE64(trailer + SectorCountField, sectors);
}

uint32_t getImageVariant(const uint8_t *trailer) {
  return util::readBE32(trailer + ImageVariantField);
}

uint64_t getSectorCount(const uint8_t *trailer) {
  return util::readBE64(trailer + SectorCountField);
}

Checksum getChecksum(const uint8_t *trailer, size_t field) {
  Checksum checksum;
  checksum.type = util::readBE32(trailer + field);
  checksum.bits = util::readBE32(trailer + field + 4);
  checksum.value = util::readBE32(trailer + field + 8);
  return checksum;
}

void setChecksumCRC32(uint8_t *trailer, size_t field, uint32_t value) {
  util::writeBE32(trailer + field, ChecksumCRC32);
  util::writeBE32(trailer + field + 4, 32);
  util::writeBE32(trailer + field + 8, value);
}

} // namespace udif
