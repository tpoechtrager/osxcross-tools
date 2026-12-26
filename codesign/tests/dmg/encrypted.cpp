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

#include "dmg/encrypted.h"

#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"
#include "harness/encrypted-image.h"
#include "test-framework/test.h"

namespace {

// A SuperBlob of one blob in 'slot', which is enough for the parser.
util::Bytes makeSuperBlob(uint32_t slot, size_t size = 28) {
  util::Bytes blob(size, 0);
  util::writeBE32(blob.data(), 0xfade0cc0);
  util::writeBE32(blob.data() + 4, static_cast<uint32_t>(size));
  util::writeBE32(blob.data() + 8, 1);
  util::writeBE32(blob.data() + 12, slot);
  util::writeBE32(blob.data() + 16, 20);
  return blob;
}

// An image with a key blob and a second entry, of the signature, that points
// to 'blob'.
util::Bytes makeImageWithSignature(const util::Bytes &blob,
                                   uint64_t offset = 1000) {
  util::Bytes image =
      harness::makeEncryptedImage(100, 4096, {{1, 40}, {3, 0}});
  util::writeBE64(image.data() + 100, offset);
  util::writeBE64(image.data() + 108, blob.size());
  std::copy(blob.begin(), blob.end(),
            image.begin() + static_cast<ptrdiff_t>(offset));
  return image;
}

bool parses(const util::Bytes &data) {
  dmg::Image image;
  std::string error;
  return dmg::parseImage(data, image, error);
}

} // unnamed namespace

TEST("what is an encrypted disk image") {
  const util::Bytes data = harness::makeEncryptedImage(100);
  CHECK(dmg::isDiskImage(data));

  // Only version 2, as for Apple's codesign; the header must be complete.
  util::Bytes changed = data;
  util::writeBE32(changed.data() + 8, 1);
  CHECK(!dmg::isDiskImage(changed));
  util::writeBE32(changed.data() + 8, 3);
  CHECK(!dmg::isDiskImage(changed));
  changed = data;
  changed[0] = 'x';
  CHECK(!dmg::isDiskImage(changed));
  CHECK(!dmg::isDiskImage(util::Bytes(data.begin(), data.begin() + 71)));
}

TEST("the header of an encrypted image") {
  const util::Bytes data =
      harness::makeEncryptedImage(1000, 4096, {{2, 564}, {1, 616}});
  dmg::Image image;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));
  CHECK(image.encrypted);
  CHECK_EQ(image.dataStart, 4096u);
  CHECK_EQ(image.dataEnd, 5096u);
  CHECK_EQ(image.signatureSize, 0u);
  CHECK(image.repSpecific == util::Bytes(data.begin(), data.begin() + 72));
  REQUIRE(image.entries.size() == 2u);
  CHECK_EQ(image.entries[0].mechanism, 2u);
  CHECK_EQ(image.entries[0].offset, 116u);
  CHECK_EQ(image.entries[1].offset, 680u);
  CHECK_EQ(image.entries[1].length, 616u);
  CHECK_EQ(std::string(dmg::getFormatName(image)), "encrypted disk image");
}

TEST("the signature entry of an encrypted image") {
  dmg::Image image;
  std::string error;

  REQUIRE(dmg::parseImage(makeImageWithSignature(makeSuperBlob(0)), image,
                          error));
  CHECK_EQ(image.signatureOffset, 1000u);
  CHECK_EQ(image.signatureSize, 28u);

  // Apple's codesign on macOS 27 takes an image as unsigned if the SuperBlob
  // has no CodeDirectory, as after --remove-signature.
  for (const util::Bytes &blob :
       {makeSuperBlob(2), dmg::makeEmptySignature()}) {
    REQUIRE(dmg::parseImage(makeImageWithSignature(blob), image, error));
    CHECK_EQ(image.signatureSize, 0u);
    CHECK_EQ(image.entries.size(), 2u);
  }

  // Offset and length of 0 are an entry without a signature.
  const util::Bytes empty = makeImageWithSignature(util::Bytes(), 0);
  REQUIRE(dmg::parseImage(empty, image, error));
  CHECK_EQ(image.signatureSize, 0u);
}

TEST("damaged headers of encrypted images") {
  const util::Bytes good = makeImageWithSignature(makeSuperBlob(0));
  REQUIRE(parses(good));

  // Offset and value of a 64-bit field that is changed.
  struct Case {
    const char *what;
    size_t offset;
    uint64_t value;
  } cases[] = {
      {"data behind the end", 64, 4096 + 101},
      {"data far behind the end", 64, ~uint64_t(0)},
      {"data in front of the table", 64, 100},
      {"blob in the header", 80, 71},
      {"blob in the table", 80, 115},
      {"blob behind the header area", 80, 4096 - 39},
      {"blob offset that overflows", 80, ~uint64_t(0) - 10},
      {"blob longer than the header area", 88, 4097},
      {"blob length that overflows", 88, ~uint64_t(0)},
      {"signature offset without length", 108, 0},
      {"signature length without offset", 100, 0},
      {"signature behind the header area", 100, 4096 - 27},
      {"signature offset that overflows", 100, ~uint64_t(0) - 10},
      {"signature length that is not its own", 108, 27},
      {"signature shorter than a SuperBlob", 108, 8},
      {"no SuperBlob at the offset", 100, 1001},
  };

  for (const Case &c : cases) {
    ut::Context context(c.what);
    util::Bytes data = good;
    util::writeBE64(data.data() + c.offset, c.value);
    CHECK(dmg::isDiskImage(data));
    CHECK(!parses(data));
  }

  // The number of entries.
  for (uint32_t count : {204u, 1025u, 0xffffffffu}) {
    ut::Context context("count " + std::to_string(count));
    util::Bytes data = good;
    util::writeBE32(data.data() + 72, count);
    CHECK(!parses(data));
  }

  // Two signatures.
  util::Bytes data = good;
  util::writeBE32(data.data() + 76, 3);
  util::writeBE64(data.data() + 80, 1000);
  util::writeBE64(data.data() + 88, 28);
  CHECK(!parses(data));

  // The header alone, without the number of entries.
  CHECK(!parses(util::Bytes(good.begin(), good.begin() + 72)));
}

TEST("a header area that is too large to read") {
  util::Bytes data = harness::makeEncryptedImage(100);
  data.resize((64 << 20) + 1, 0);
  util::writeBE64(data.data() + 64, data.size());
  CHECK(!parses(data));
}

TEST("the header of an encrypted image with a signature") {
  const util::Bytes data = harness::makeEncryptedImage(100, 4096);
  const util::Bytes signature = makeSuperBlob(0, 100);
  dmg::Image image;
  util::Bytes header;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));
  REQUIRE(dmg::makeEncryptedHeader(dmg::MemorySource(data), image, signature,
                                   header, error));
  REQUIRE(header.size() == 4096u);

  // As Apple's codesign lays it out: the key blob moves behind the table of
  // two entries, the signature follows it, and zeros follow that.
  util::Bytes expected(data.begin(), data.begin() + 72);
  expected.resize(4096, 0);
  util::writeBE32(expected.data() + 72, 2);
  util::writeBE32(expected.data() + 76, 1);
  util::writeBE64(expected.data() + 80, 116);
  util::writeBE64(expected.data() + 88, 40);
  util::writeBE32(expected.data() + 96, 3);
  util::writeBE64(expected.data() + 100, 156);
  util::writeBE64(expected.data() + 108, 100);
  std::copy(data.begin() + 96, data.begin() + 136, expected.begin() + 116);
  std::copy(signature.begin(), signature.end(), expected.begin() + 156);
  CHECK(header == expected);
}

TEST("room for a signature in an encrypted image") {
  const util::Bytes data = harness::makeEncryptedImage(100, 300);
  dmg::Image image;
  util::Bytes header;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));

  // 76, two entries and the key blob are 156 bytes. As for Apple's codesign,
  // one byte must stay free.
  CHECK(dmg::fitsEncryptedImage(image, 143));
  CHECK(!dmg::fitsEncryptedImage(image, 144));
  CHECK(dmg::makeEncryptedHeader(dmg::MemorySource(data), image,
                                 makeSuperBlob(0, 143), header, error));
  CHECK(!dmg::makeEncryptedHeader(dmg::MemorySource(data), image,
                                  makeSuperBlob(0, 144), header, error));
  CHECK_EQ(error, "the signature does not fit in front of the data of the "
                  "encrypted image");
}
