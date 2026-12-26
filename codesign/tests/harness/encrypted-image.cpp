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

#include "harness/encrypted-image.h"

#include <algorithm>
#include <cstring>

#include "test-framework/test.h"

namespace harness {

util::Bytes makeEncryptedImage(size_t dataSize, size_t headerSize,
                               const KeyBlobs &blobs) {
  util::Bytes image(headerSize, 0);
  size_t offset = 76 + 20 * blobs.size();

  REQUIRE(offset <= headerSize);
  memcpy(image.data(), "encrcdsa", 8);
  util::writeBE32(image.data() + 8, 2);
  util::writeBE64(image.data() + 56, dataSize);
  util::writeBE64(image.data() + 64, headerSize);
  util::writeBE32(image.data() + 72, static_cast<uint32_t>(blobs.size()));

  for (size_t i = 0; i < blobs.size(); ++i) {
    uint8_t *entry = image.data() + 76 + 20 * i;
    util::writeBE32(entry, blobs[i].first);
    util::writeBE64(entry + 4, offset);
    util::writeBE64(entry + 12, blobs[i].second);
    REQUIRE(blobs[i].second <= headerSize - offset);

    for (size_t n = 0; n < blobs[i].second; ++n)
      image[offset + n] = static_cast<uint8_t>(blobs[i].first * 64 + n);

    offset += blobs[i].second;
  }

  for (size_t i = 0; i < dataSize; ++i)
    image.push_back(static_cast<uint8_t>(5 + 11 * i));

  return image;
}

util::Bytes getKeyBlobs(const util::Bytes &image) {
  const uint32_t count = util::readBE32(image.data() + 72);
  util::Bytes blobs;

  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t *entry = image.data() + 76 + 20 * i;

    // The signature has mechanism 3.
    if (util::readBE32(entry) == 3)
      continue;

    const uint64_t offset = util::readBE64(entry + 4);
    const uint64_t length = util::readBE64(entry + 12);
    REQUIRE(offset <= image.size() && length <= image.size() - offset);
    blobs.insert(blobs.end(),
                 image.begin() + static_cast<ptrdiff_t>(offset),
                 image.begin() + static_cast<ptrdiff_t>(offset + length));
  }

  return blobs;
}

util::Bytes getEncryptedData(const util::Bytes &image) {
  const uint64_t start = util::readBE64(image.data() + 64);
  REQUIRE(start <= image.size());
  return util::Bytes(image.begin() + static_cast<ptrdiff_t>(start),
                     image.end());
}

} // namespace harness
