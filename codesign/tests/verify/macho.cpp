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

#include "common/codesign/verify/macho.h"

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "sign/macho.h"
#include "test-framework/test.h"

namespace {

util::Bytes signedFixture(const std::string &name,
                          const sign::Options &options = sign::Options()) {
  util::Bytes data = harness::readMachO(name);
  std::string error;
  REQUIRE(sign::signMachO(data, name, options, error));
  return data;
}

} // unnamed namespace

TEST("signed fixtures are valid") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const verify::Result result =
        verify::verifyMachO(signedFixture(name), verify::Options());
    CHECK_EQ(result.status, verify::VALID);
    CHECK_EQ(result.detail, "");
  }
}

TEST("a changed byte anywhere is found") {
  const util::Bytes good = signedFixture("x86_64-versionmin");
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(good, image, error));

  // The load commands, code, __LINKEDIT and each blob of the signature.
  const size_t offsets[] = {20, 600, 5000, image.signatureOffset - 1,
                            image.signatureOffset + 40,
                            image.signatureOffset + 200,
                            image.signatureOffset + 400};

  for (size_t offset : offsets) {
    ut::Context context(std::to_string(offset));
    util::Bytes data = good;
    data[offset] ^= 0x40;
    const verify::Result result =
        verify::verifyMachO(data, verify::Options());
    CHECK(result.status == verify::INVALID ||
          result.status == verify::UNSUITABLE);
  }
}

TEST("Info.plist and CodeResources of a bundle") {
  sign::Options options;
  options.hasInfoPlist = true;
  options.infoPlist = util::toBytes("<plist/>");
  options.hasResources = true;
  options.resources = util::toBytes("resources");
  const util::Bytes data = signedFixture("arm64-exe", options);

  verify::Options verifyOptions;
  // Apple's codesign on macOS 26 reports the framework executables of
  // Xcode 27.3, copied without their Info.plist, as "invalid Info.plist".
  verify::Result result = verify::verifyMachO(data, verifyOptions);
  CHECK_EQ(result.status, verify::INVALID_INFO_PLIST);
  CHECK_EQ(result.detail, "Info.plist is bound but missing");
  CHECK_EQ(result.architecture, "arm64");

  verifyOptions.hasInfoPlist = true;
  verifyOptions.infoPlist = options.infoPlist;
  // Apple's codesign on macOS 26 reports a missing or changed
  // CodeResources as an invalid resource directory, without the
  // architecture.
  result = verify::verifyMachO(data, verifyOptions);
  CHECK_EQ(result.status, verify::INVALID_RESOURCE_DIRECTORY);
  CHECK_EQ(result.architecture, "");

  verifyOptions.hasResources = true;
  verifyOptions.resources = util::toBytes("changed");
  result = verify::verifyMachO(data, verifyOptions);
  CHECK_EQ(result.status, verify::INVALID_RESOURCE_DIRECTORY);

  // A quick check, as for nested code without --deep, leaves it out.
  verifyOptions.quick = true;
  CHECK_EQ(verify::verifyMachO(data, verifyOptions).status, verify::VALID);
  verifyOptions.quick = false;

  verifyOptions.resources = options.resources;
  CHECK_EQ(verify::verifyMachO(data, verifyOptions).status, verify::VALID);
}

TEST("the architecture of a problem and a missing architecture") {
  util::Bytes data = signedFixture("universal3");
  verify::Options options;
  options.architecture = "armv7";
  CHECK_EQ(verify::verifyMachO(data, options).status,
           verify::NO_ARCHITECTURE);

  options.architecture = "arm64e";
  CHECK_EQ(verify::verifyMachO(data, options).status, verify::VALID);

  const verify::Result notSigned =
      verify::verifyMachO(harness::readMachO("universal"), verify::Options());
  CHECK_EQ(notSigned.status, verify::NOT_SIGNED);
  // The native architecture is checked first.
#if defined(__aarch64__) || defined(__arm__)
  CHECK_EQ(notSigned.architecture, "arm64");
#else
  CHECK_EQ(notSigned.architecture, "x86_64");
#endif
}

TEST("data of a universal file that belongs to no architecture") {
  const util::Bytes good = signedFixture("universal3");
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(good, container, error));
  REQUIRE(container.slices.size() == 3);
  const auto check = [](const util::Bytes &data, bool strict) {
    verify::Options options;
    options.strict = strict;
    return verify::verifyMachO(data, options).status;
  };
  CHECK_EQ(check(good, true), verify::VALID);

  // After the last slice, also zeros.
  for (uint8_t byte : {0, 1}) {
    util::Bytes data = good;
    data.push_back(byte);
    CHECK_EQ(check(data, true), verify::BAD_MAIN_EXECUTABLE);
    CHECK_EQ(check(data, false), verify::VALID);
  }

  // After the header and between two slices.
  for (uint64_t offset : {container.headerSize,
                          container.slices[1].offset - 1}) {
    util::Bytes data = good;
    REQUIRE(data[offset] == 0);
    data[offset] = 1;
    CHECK_EQ(check(data, true), verify::BAD_MAIN_EXECUTABLE);
    CHECK_EQ(check(data, false), verify::VALID);
  }

  // More padding than the alignment (2^14) needs.
  util::Bytes data = good;
  const macho::Slice &last = container.slices[2];
  data.insert(data.begin() + static_cast<ptrdiff_t>(last.offset), 0x4000, 0);
  util::writeBE32(data.data() + 8 + 2 * 20 + 8,
                  static_cast<uint32_t>(last.offset + 0x4000));
  CHECK_EQ(check(data, true), verify::BAD_MAIN_EXECUTABLE);
  CHECK_EQ(check(data, false), verify::VALID);
}

TEST("a signature that is not ad hoc needs a CMS check") {
  // An ad-hoc signature without the flag stands for one with a
  // certificate whose CMS blob is empty.
  sign::Options options;
  options.hasFlags = true;
  util::Bytes data = signedFixture("x86_64-exe", options);
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(data, image, error));
  // The flags of the CodeDirectory: SuperBlob header 12 + 3 index entries.
  const size_t flags = image.signatureOffset + 12 + 3 * 8 + 12;
  util::writeBE32(data.data() + flags, 0);

  verify::Options verifyOptions;
  verify::Result result = verify::verifyMachO(data, verifyOptions);
  CHECK_EQ(result.status, verify::INVALID);
  CHECK_EQ(result.detail, "the CMS signature cannot be checked");

  bool called = false;
  verifyOptions.verifyCMS = [&](const signature::EmbeddedSignature &embedded,
                                std::vector<requirements::Certificate> &,
                                std::string &message) {
    called = true;
    CHECK(embedded.getCMS().empty());
    message = "no signer";
    return verify::EXPIRED;
  };
  result = verify::verifyMachO(data, verifyOptions);
  CHECK(called);
  CHECK_EQ(result.status, verify::EXPIRED);
  CHECK_EQ(result.detail, "no signer");
}
