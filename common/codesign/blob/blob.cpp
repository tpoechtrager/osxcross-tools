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

#include "common/codesign/blob/blob.h"

namespace blob {

util::Bytes make(uint32_t magic, const util::Bytes &content) {
  util::Bytes blob;
  util::appendBE32(blob, magic);
  util::appendBE32(blob, static_cast<uint32_t>(content.size() + 8));
  util::append(blob, content);
  return blob;
}

uint32_t getMagic(const util::Bytes &blob) {
  return blob.size() >= 8 ? util::readBE32(blob.data()) : 0;
}

util::Bytes makeSuperBlob(uint32_t magic, const std::vector<Entry> &entries) {
  const size_t headerSize = 12 + 8 * entries.size();
  size_t length = headerSize;

  for (const Entry &entry : entries)
    length += entry.payload.size();

  util::Bytes out;
  util::appendBE32(out, magic);
  util::appendBE32(out, static_cast<uint32_t>(length));
  util::appendBE32(out, static_cast<uint32_t>(entries.size()));
  size_t offset = headerSize;

  for (const Entry &entry : entries) {
    util::appendBE32(out, entry.type);
    util::appendBE32(out, static_cast<uint32_t>(offset));
    offset += entry.payload.size();
  }

  for (const Entry &entry : entries)
    util::append(out, entry.payload);

  return out;
}

bool parseSuperBlob(const uint8_t *data, size_t size, uint32_t magic,
                    const Profile &profile, std::vector<Entry> &entries,
                    std::string &error) {
  if (size < 12 || util::readBE32(data) != magic) {
    error = "the code signature is not a SuperBlob";
    return false;
  }

  const uint32_t length = util::readBE32(data + 4);
  const uint32_t count = util::readBE32(data + 8);

  if (length < 12 || length > size || (profile.exactLength && length != size) ||
      (profile.maxLength && length > profile.maxLength) ||
      count > (length - 12) / 8) {
    error = "the SuperBlob of the code signature has an invalid length";
    return false;
  }

  std::vector<Entry> result;
  const size_t payloadStart = 12 + 8 * static_cast<size_t>(count);
  const size_t lowestOffset = profile.allowOffsetInIndex ? 0 : payloadStart;
  // Bound the bytes copied even if multiple indexes name the same blob.
  size_t remaining = length - lowestOffset;

  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t type = util::readBE32(data + 12 + 8 * i);
    const uint32_t offset = util::readBE32(data + 16 + 8 * i);

    if (offset < lowestOffset || offset > length - 8) {
      error = "blob " + std::to_string(i) + " is outside of the SuperBlob";
      return false;
    }

    const uint32_t blobLength = util::readBE32(data + offset + 4);

    if (blobLength < profile.minBlobLength || blobLength > length - offset ||
        (profile.boundTotal && blobLength > remaining)) {
      error = "blob " + std::to_string(i) + " has an invalid length";
      return false;
    }

    if (profile.boundTotal)
      remaining -= blobLength;

    Entry entry;
    entry.type = type;
    entry.payload.assign(data + offset, data + offset + blobLength);
    result.push_back(entry);
  }

  entries = result;
  return true;
}

const Entry *find(const std::vector<Entry> &entries, uint32_t type) {
  for (const Entry &entry : entries) {
    if (entry.type == type)
      return &entry;
  }

  return nullptr;
}

} // namespace blob
