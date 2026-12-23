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

#include "common/formats/image/apfs/object.h"

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

ObjectHeader parseObjectHeader(const uint8_t *object) {
  ObjectHeader header;
  header.checksum = util::readLE64(object);
  header.id = util::readLE64(object + 8);
  header.transaction = util::readLE64(object + 16);
  header.type = util::readLE32(object + 24);
  header.subtype = util::readLE32(object + 28);
  return header;
}

uint64_t computeChecksum(const uint8_t *object, size_t size) {
  static const uint64_t Modulus = 0xffffffffu;
  uint64_t low = 0;
  uint64_t high = 0;

  // The sums of MaxBlockSize / 4 words fit into 64 bits, so that they are
  // reduced only at the end.
  for (size_t i = 8; i + 4 <= size; i += 4) {
    low += util::readLE32(object + i);
    high += low;
  }

  low %= Modulus;
  high %= Modulus;
  const uint64_t first = Modulus - (low + high) % Modulus;
  const uint64_t second = Modulus - (low + first) % Modulus;
  return second << 32 | first;
}

void ObjectReader::init(const archive::Source &source, uint32_t blockSize,
                        uint64_t blockCount, uint64_t transaction) {
  this->source = &source;
  blockBytes = blockSize;
  blocks = blockCount;
  newestTransaction = transaction;
}

bool ObjectReader::read(uint64_t block, uint64_t offset, uint8_t *buffer,
                        size_t size, std::string &error) const {
  const uint64_t end = blocks * blockBytes;

  if (block >= blocks || offset > end - block * blockBytes ||
      size > end - block * blockBytes - offset) {
    error = "block " + std::to_string(block) + " is not in the container";
    return false;
  }

  return source->read(block * blockBytes + offset, buffer, size, error);
}

bool ObjectReader::readObject(const char *what, uint64_t block, uint32_t size,
                              uint64_t id, uint32_t type, uint32_t subtype,
                              std::vector<uint8_t> &object,
                              std::string &error) const {
  object.resize(size);
  std::string reason;

  if (!read(block, 0, object.data(), size, reason)) {
    error = std::string("cannot read the ") + what + ": " + reason;
    return false;
  }

  const ObjectHeader header = parseObjectHeader(object.data());

  if (computeChecksum(object.data(), size) != header.checksum)
    reason = "wrong checksum";
  else if (header.type != type || header.subtype != subtype)
    reason = "another type of object";
  else if (header.id != id)
    reason = "another object";
  else if (header.transaction > newestTransaction)
    reason = "newer than the container superblock";
  else
    return true;

  error = std::string("damaged ") + what + " at block " +
          std::to_string(block) + ": " + reason;
  return false;
}

} // namespace apfs
} // namespace image
