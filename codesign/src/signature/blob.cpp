/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "signature/blob.h"

namespace signature {

util::Bytes makeBlob(uint32_t magic, const util::Bytes &content) {
  util::Bytes blob;
  util::appendBE32(blob, magic);
  util::appendBE32(blob, static_cast<uint32_t>(content.size() + 8));
  util::append(blob, content);
  return blob;
}

uint32_t getBlobMagic(const util::Bytes &blob) {
  return blob.size() >= 8 ? util::readBE32(blob.data()) : 0;
}

util::Bytes makeSuperBlob(uint32_t magic,
                          const std::vector<BlobEntry> &entries) {
  const size_t headerSize = 12 + 8 * entries.size();
  size_t length = headerSize;

  for (const BlobEntry &entry : entries)
    length += entry.blob.size();

  util::Bytes out;
  util::appendBE32(out, magic);
  util::appendBE32(out, static_cast<uint32_t>(length));
  util::appendBE32(out, static_cast<uint32_t>(entries.size()));
  size_t offset = headerSize;

  for (const BlobEntry &entry : entries) {
    util::appendBE32(out, entry.slot);
    util::appendBE32(out, static_cast<uint32_t>(offset));
    offset += entry.blob.size();
  }

  for (const BlobEntry &entry : entries)
    util::append(out, entry.blob);

  return out;
}

bool parseSuperBlob(const uint8_t *data, size_t size, uint32_t magic,
                    std::vector<BlobEntry> &entries, std::string &error) {
  if (size < 12 || util::readBE32(data) != magic) {
    error = "the code signature is not a SuperBlob";
    return false;
  }

  const uint32_t length = util::readBE32(data + 4);
  const uint32_t count = util::readBE32(data + 8);

  if (length < 12 || length > size || length > MaxBlobSize ||
      count > (length - 12) / 8) {
    error = "the SuperBlob of the code signature has an invalid length";
    return false;
  }

  std::vector<BlobEntry> result;
  // Bound the bytes copied even if multiple indexes name the same blob.
  size_t remaining = length - (12 + 8 * count);

  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t slot = util::readBE32(data + 12 + 8 * i);
    const uint32_t offset = util::readBE32(data + 16 + 8 * i);

    if (offset < 12 + 8 * count || offset > length - 8) {
      error = "blob " + std::to_string(i) + " is outside of the SuperBlob";
      return false;
    }

    const uint32_t blobLength = util::readBE32(data + offset + 4);

    if (blobLength < 8 || blobLength > length - offset ||
        blobLength > remaining) {
      error = "blob " + std::to_string(i) + " has an invalid length";
      return false;
    }

    remaining -= blobLength;
    BlobEntry entry;
    entry.slot = slot;
    entry.blob.assign(data + offset, data + offset + blobLength);
    result.push_back(entry);
  }

  entries = result;
  return true;
}

const BlobEntry *findBlob(const std::vector<BlobEntry> &entries,
                          uint32_t slot) {
  for (const BlobEntry &entry : entries) {
    if (entry.slot == slot)
      return &entry;
  }

  return nullptr;
}

} // namespace signature
