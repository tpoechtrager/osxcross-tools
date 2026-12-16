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

#include "test-framework/test.h"

namespace {

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

} // unnamed namespace

TEST("a SuperBlob and its index") {
  const util::Bytes requirements = signature::makeBlob(
      signature::MagicRequirements, util::Bytes(4, 0));
  CHECK_EQ(util::toHex(requirements), "fade0c010000000c00000000");
  const util::Bytes wrapper =
      signature::makeBlob(signature::MagicBlobWrapper, util::Bytes());

  const util::Bytes super = signature::makeSuperBlob(
      signature::MagicEmbeddedSignature,
      {{signature::SlotRequirements, requirements},
       {signature::SlotSignature, wrapper}});

  // magic, length, count, then (slot, offset) for each blob.
  CHECK_EQ(util::toHex(super), "fade0cc0" "00000030" "00000002"
                               "00000002" "0000001c"
                               "00010000" "00000028"
                               "fade0c01" "0000000c" "00000000"
                               "fade0b01" "00000008");

  // Room after the SuperBlob does not matter.
  util::Bytes padded = super;
  padded.resize(100, 0);
  std::vector<signature::BlobEntry> entries;
  std::string error;
  REQUIRE(signature::parseSuperBlob(padded.data(), padded.size(),
                                    signature::MagicEmbeddedSignature,
                                    entries, error));
  REQUIRE(entries.size() == 2);
  CHECK_EQ(entries[0].slot, signature::SlotRequirements);
  CHECK(entries[0].blob == requirements);
  CHECK(signature::findBlob(entries, signature::SlotSignature)->blob ==
        wrapper);
  CHECK(signature::findBlob(entries, signature::SlotEntitlements) == nullptr);
  CHECK_EQ(signature::getBlobMagic(wrapper), signature::MagicBlobWrapper);
}

TEST("damaged SuperBlobs") {
  struct Case {
    const char *name;
    const char *hex;
    const char *error;
  };

  const Case cases[] = {
      {"other magic", "fade0cc10000000c00000000",
       "the code signature is not a SuperBlob"},
      {"too long", "fade0cc00000ffff00000000",
       "the SuperBlob of the code signature has an invalid length"},
      {"too many", "fade0cc00000000c00000001",
       "the SuperBlob of the code signature has an invalid length"},
      {"offset outside", "fade0cc000000014000000010000000200000100",
       "blob 0 is outside of the SuperBlob"},
      {"two indexes into the same short payload",
       "fade0cc00000002400000002000000020000001c000000030000001c"
       "fade0c0100000008",
       "blob 1 has an invalid length"},
      {"blob too long",
       "fade0cc00000001c0000000100000002" "00000014" "fade0c01000000ff",
       "blob 0 has an invalid length"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const util::Bytes data = hex(c.hex);
    std::vector<signature::BlobEntry> entries;
    std::string error;
    CHECK(!signature::parseSuperBlob(data.data(), data.size(),
                                     signature::MagicEmbeddedSignature,
                                     entries, error));
    CHECK_EQ(error, c.error);
  }
}
