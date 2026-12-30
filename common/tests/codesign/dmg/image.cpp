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

#include "common/codesign/dmg/image.h"

#include "common/codesign/signature/slots.h"
#include "test-framework/test.h"

namespace {

blob::Entry entry(uint32_t type, uint32_t magic, size_t size) {
  blob::Entry result;
  result.type = type;
  result.payload = blob::make(magic, util::Bytes(size, 0x5a));
  return result;
}

// An image with 100 bytes of data and this signature.
util::Bytes makeImage(const util::Bytes &signature) {
  util::Bytes image(100, 0x11);
  util::Bytes trailer(512, 0);
  util::writeBE32(trailer.data(), 0x6b6f6c79);
  util::writeBE32(trailer.data() + 4, 4);
  util::writeBE64(trailer.data() + 296, image.size());
  util::writeBE64(trailer.data() + 304, signature.size());
  util::append(image, signature);
  util::append(image, trailer);
  return image;
}

bool readBlobs(const util::Bytes &signature, std::string &error) {
  const util::Bytes data = makeImage(signature);
  dmg::MemorySource source(data);
  dmg::Image image;
  std::vector<blob::Entry> entries;
  return dmg::parseUdifImage(source, image, error) &&
         dmg::readDiskImageBlobs(source, image, entries, error);
}

util::Bytes superBlob(const std::vector<blob::Entry> &entries) {
  return blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
}

} // unnamed namespace

TEST("the entries of an image for writing them again") {
  const blob::Entry directory =
      entry(signature::SlotCodeDirectory, blob::MagicCodeDirectory, 40);
  const blob::Entry ticket =
      entry(signature::SlotTicket, blob::MagicBlobWrapper, 8);
  std::string error;
  CHECK(readBlobs(superBlob({directory, ticket}), error));
  CHECK(!readBlobs(superBlob({directory, ticket, ticket}), error));
  CHECK_EQ(error, "the signature has two entries of the same type");
  CHECK(!readBlobs(
      superBlob({entry(signature::SlotTicket, blob::MagicCodeDirectory, 8)}),
      error));
  CHECK_EQ(error, "an entry of the signature has a wrong magic");

  // Unused bytes at the end, which a rebuild would drop.
  util::Bytes longer = superBlob({directory});
  longer.insert(longer.end(), 4, 0);
  util::writeBE32(longer.data() + 4, static_cast<uint32_t>(longer.size()));
  CHECK(!readBlobs(longer, error));
  CHECK_EQ(error, "the signature has unused bytes");

  // Two entries that share a blob.
  util::Bytes shared = superBlob({directory, ticket});
  util::writeBE32(shared.data() + 24, util::readBE32(shared.data() + 16));
  CHECK(!readBlobs(shared, error));
}
