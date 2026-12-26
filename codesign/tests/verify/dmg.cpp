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

#include "verify/dmg.h"

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/udif/trailer.h"
#include "dmg/dmg.h"
#include "sign/dmg.h"
#include "common/codesign/signature/code-directory.h"
#include "test-framework/files.h"
#include "harness/encrypted-image.h"
#include "test-framework/test.h"

namespace {

util::Bytes signedImage(const sign::Options &options = sign::Options()) {
  std::string content;
  REQUIRE(ut::readFile(harness::dataPath("dmg/small.dmg"), content));
  util::Bytes data = util::toBytes(content);
  std::string error;
  REQUIRE(sign::signDiskImage(data, "small.dmg", options, error));
  return data;
}

} // unnamed namespace

TEST("signed disk images are valid") {
  sign::Options options;
  CHECK_EQ(verify::verifyDiskImage(signedImage(options), verify::Options())
               .status,
           verify::VALID);

  options.hashTypes = {signature::HashTypeSHA1, signature::HashTypeSHA256};
  options.hasPageSize = true;
  options.pageSize = 1024;
  options.hasEntitlements = true;
  options.entitlements = "<plist><dict><key>a</key><true/></dict></plist>";
  options.forceLibraryEntitlements = true;
  const verify::Result result =
      verify::verifyDiskImage(signedImage(options), verify::Options());
  CHECK_EQ(result.status, verify::VALID);
  CHECK_EQ(result.detail, "");
}

TEST("changes to a signed disk image are found") {
  const util::Bytes good = signedImage();
  dmg::Image image;
  std::string error;
  REQUIRE(dmg::parseImage(good, image, error));
  const size_t trailer = good.size() - udif::TrailerSize;

  // The data, the requirements blob and a field of the trailer that
  // codesign does not read otherwise (its checksum).
  struct Case {
    size_t offset;
    const char *detail;
  } cases[] = {
      {100, "page 0 has been modified"},
      {trailer - 20, "special slot 2 has been modified"},
      {trailer + 360, "special slot 6 has been modified"},
  };

  for (const Case &c : cases) {
    ut::Context context(std::to_string(c.offset));
    util::Bytes data = good;
    data[c.offset] ^= 1;
    const verify::Result result =
        verify::verifyDiskImage(data, verify::Options());
    CHECK_EQ(result.status, verify::INVALID);
    CHECK_EQ(result.detail, c.detail);
  }
}

TEST("unsigned disk images") {
  std::string content;
  REQUIRE(ut::readFile(harness::dataPath("dmg/small.dmg"), content));
  CHECK_EQ(verify::verifyDiskImage(util::toBytes(content), verify::Options())
               .status,
           verify::NOT_SIGNED);
}

TEST("changes to a signed encrypted image are found") {
  util::Bytes data = harness::makeEncryptedImage(5000);
  std::string error;
  REQUIRE(sign::signDiskImage(data, "small.dmg", sign::Options(), error));
  CHECK_EQ(verify::verifyDiskImage(data, verify::Options()).status,
           verify::VALID);

  // The first and the last byte of the data and two of the header.
  for (size_t offset : {size_t(4096), data.size() - 1, size_t(40),
                        size_t(63)}) {
    ut::Context context("offset " + std::to_string(offset));
    util::Bytes changed = data;
    changed[offset] ^= 1;
    CHECK_EQ(verify::verifyDiskImage(changed, verify::Options()).status,
             verify::INVALID);
  }

  // The key blobs behind the table and the free space are not signed.
  util::Bytes changed = data;
  changed[116] ^= 1;
  changed[4095] ^= 1;
  CHECK_EQ(verify::verifyDiskImage(changed, verify::Options()).status,
           verify::VALID);

  changed = data;
  changed.push_back(0);
  CHECK_EQ(verify::verifyDiskImage(changed, verify::Options()).status,
           verify::INVALID);
}
