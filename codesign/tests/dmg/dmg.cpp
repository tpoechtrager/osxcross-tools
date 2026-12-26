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

#include "dmg/dmg.h"

#include "common/base/util/bytes.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "test-framework/test.h"

namespace {

// 'dataSize' bytes of data and a trailer as UDIF writes it, with the
// fields of a signature at bytes 296 and 304.
util::Bytes makeImage(size_t dataSize, uint64_t offset = 0,
                      uint64_t length = 0) {
  util::Bytes data(dataSize, 0x11);
  util::Bytes trailer(512, 0);
  util::writeBE32(trailer.data(), 0x6b6f6c79);
  util::writeBE32(trailer.data() + 4, 4);
  util::writeBE32(trailer.data() + 8, 512);
  util::writeBE64(trailer.data() + 296, offset);
  util::writeBE64(trailer.data() + 304, length);
  data.insert(data.end(), trailer.begin(), trailer.end());
  return data;
}

// An image of 'dataSize' bytes followed by an empty SuperBlob of 'size'
// bytes with this magic and length field.
util::Bytes makeSignedImage(size_t dataSize, uint32_t size,
                            uint32_t magic = 0xfade0cc0,
                            uint32_t lengthField = 0) {
  util::Bytes image = makeImage(dataSize, dataSize, size);
  util::Bytes blob(size, 0);
  util::writeBE32(blob.data(), magic);
  util::writeBE32(blob.data() + 4, lengthField ? lengthField : size);
  image.insert(image.begin() + static_cast<ptrdiff_t>(dataSize),
               blob.begin(), blob.end());
  return image;
}

} // unnamed namespace

TEST("what is a disk image") {
  // Measured with Apple's codesign on macOS 26: 8 bytes before the
  // trailer are enough, 7 are not; the version must be 4, the header
  // size field is not checked.
  CHECK(dmg::isDiskImage(makeImage(8)));
  CHECK(!dmg::isDiskImage(makeImage(7)));
  CHECK(!dmg::isDiskImage(util::Bytes(1000, 0)));

  util::Bytes data = makeImage(100);
  util::writeBE32(data.data() + 100 + 4, 3);
  CHECK(!dmg::isDiskImage(data));

  data = makeImage(100);
  util::writeBE32(data.data() + 100 + 8, 0);
  CHECK(dmg::isDiskImage(data));
}

TEST("the trailer of an unsigned image") {
  const util::Bytes data = makeImage(1000);
  dmg::Image image;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));
  CHECK_EQ(image.dataEnd, 1000u);
  CHECK_EQ(image.signatureSize, 0u);

  // The trailer of the file with the offset filled in.
  util::Bytes expected(data.begin() + 1000, data.end());
  util::writeBE64(expected.data() + 296, 1000);
  CHECK(image.repSpecific == expected);

  // An offset without a length ends the data, as with Apple's codesign.
  REQUIRE(dmg::parseImage(makeImage(1000, 600), image, error));
  CHECK_EQ(image.dataEnd, 600u);
  CHECK_EQ(util::readBE64(image.repSpecific.data() + 296), 600u);
}

TEST("the trailer of a signed image") {
  const util::Bytes data = makeSignedImage(1000, 64);
  dmg::Image image;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));
  CHECK_EQ(image.dataEnd, 1000u);
  CHECK_EQ(image.signatureSize, 64u);
  // Slot 6 binds the trailer without the length.
  CHECK_EQ(util::readBE64(image.repSpecific.data() + 296), 1000u);
  CHECK_EQ(util::readBE64(image.repSpecific.data() + 304), 0u);

  const util::Bytes blob(10, 0xab);
  const util::Bytes assembled = dmg::assemble(data, image, blob);
  REQUIRE(assembled.size() == 1000 + 10 + 512);
  CHECK(util::Bytes(assembled.begin(), assembled.begin() + 1000) ==
        util::Bytes(data.begin(), data.begin() + 1000));
  CHECK(util::Bytes(assembled.begin() + 1000, assembled.begin() + 1010) ==
        blob);
  CHECK_EQ(util::readBE64(assembled.data() + 1010 + 296), 1000u);
  CHECK_EQ(util::readBE64(assembled.data() + 1010 + 304), 10u);
}

TEST("signature fields that Apple's codesign rejects") {
  // Measured with Apple's codesign on macOS 26, which reports "disk image
  // format unrecognized, invalid, or unsuitable" for each.
  struct Case {
    const char *what;
    util::Bytes data;
  } cases[] = {
      {"a gap before the trailer", makeImage(1000, 900, 50)},
      {"beyond the trailer", makeImage(1000, 900, 200)},
      {"offset beyond the trailer", makeImage(1000, 2000)},
      {"another magic", makeSignedImage(1000, 64, 0xfade0c02)},
      {"another length", makeSignedImage(1000, 64, 0xfade0cc0, 56)},
      {"too small", makeSignedImage(1000, 8)},
  };

  for (const Case &c : cases) {
    ut::Context context(c.what);
    dmg::Image image;
    std::string error;
    CHECK(!dmg::parseImage(c.data, image, error));
    CHECK(!error.empty());
  }
}

TEST("reading the embedded signature of a disk image") {
  signature::CodeDirectory directory;
  directory.identifier = "image-id";
  directory.hashType = signature::HashTypeSHA256;
  blob::Entry entry;
  entry.type = signature::SlotCodeDirectory;
  entry.payload = directory.encode();
  const util::Bytes superBlob = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature,
      std::vector<blob::Entry>(1, entry));
  util::Bytes data = makeImage(1000, 1000, superBlob.size());
  data.insert(data.begin() + 1000, superBlob.begin(), superBlob.end());

  dmg::Image image;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));
  signature::EmbeddedSignature embedded;
  REQUIRE(dmg::readDiskImageSignature(data, image, embedded, error));
  CHECK_EQ(embedded.directories.size(), 1u);
  CHECK_EQ(embedded.getPrimary().identifier, "image-id");
  CHECK_EQ(embedded.superBlobSize, superBlob.size());

  // An unsigned image has no signature to read.
  const util::Bytes unsignedData = makeImage(1000);
  REQUIRE(dmg::parseImage(unsignedData, image, error));
  CHECK(!dmg::readDiskImageSignature(unsignedData, image, embedded, error));
  CHECK_EQ(error, "code object is not signed at all");

  // A SuperBlob without a CodeDirectory is not a signature.
  const util::Bytes empty = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature, std::vector<blob::Entry>());
  data = makeImage(1000, 1000, empty.size());
  data.insert(data.begin() + 1000, empty.begin(), empty.end());
  REQUIRE(dmg::parseImage(data, image, error));
  CHECK(!dmg::readDiskImageSignature(data, image, embedded, error));
  CHECK_EQ(error, "the code signature has no CodeDirectory");
}
