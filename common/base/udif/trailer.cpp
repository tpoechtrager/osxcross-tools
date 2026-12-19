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

} // namespace udif
