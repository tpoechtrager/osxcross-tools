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

#include "sign/dmg.h"

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/udif/trailer.h"
#include "dmg/dmg.h"
#include "harness/csverify.h"
#include "sign/common.h"
#include "common/codesign/signature/code-directory.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes readImage(const std::string &name) {
  std::string content;

  if (!ut::readFile(harness::dataPath("dmg/" + name), content))
    FAIL("cannot read the fixture dmg/" + name);

  return util::toBytes(content);
}

// Signs dmg/<name> as 'as' with the options, writes it to the temporary
// directory and checks it with csverify.py.
harness::SignatureCheck signAndCheck(const std::string &name,
                                     const std::string &as,
                                     const sign::Options &options,
                                     util::Bytes *signedData = nullptr) {
  util::Bytes data = readImage(name);
  std::string error;

  if (!sign::signDiskImage(data, as, options, error))
    FAIL("cannot sign " + name + ": " + error);

  const std::string path = ut::tmpDir() + "/" + as;
  REQUIRE(ut::writeFile(path, util::toString(data), 0644));

  if (signedData)
    *signedData = data;

  return harness::checkSignature(path);
}

const std::string Entitlements =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<plist version=\"1.0\"><dict>"
    "<key>com.apple.security.get-task-allow</key><true/>"
    "</dict></plist>\n";

} // unnamed namespace

TEST("the CodeDirectory version of a large file has codeLimit64") {
  CHECK_EQ(sign::getDirectoryVersion(0xffffffffu, ""),
           signature::VersionScatter);
  CHECK_EQ(sign::getDirectoryVersion(0xffffffffu, "TEAM123456"),
           signature::VersionTeamID);
  CHECK_EQ(sign::getDirectoryVersion(0x100000000ULL, ""),
           signature::VersionCodeLimit64);
  CHECK_EQ(sign::getDirectoryVersion(0x100000000ULL, "TEAM123456"),
           signature::VersionCodeLimit64);
}

TEST("ad-hoc signatures of disk images") {
  for (const char *name : {"small.dmg", "mid.dmg"}) {
    ut::Context context(name);
    const util::Bytes original = readImage(name);
    util::Bytes data;
    const harness::SignatureCheck check =
        signAndCheck(name, "image.dmg", sign::Options(), &data);
    CHECK(check.isValid());
    CHECK_EQ(check.errors, "");

    // The signature replaces nothing: it goes between the data and the
    // trailer.
    const uint64_t dataEnd = original.size() - udif::TrailerSize;
    CHECK_EQ(check.get("0.dataoff"), std::to_string(dataEnd));
    CHECK(util::Bytes(data.begin(),
                      data.begin() + static_cast<ptrdiff_t>(dataEnd)) ==
          util::Bytes(original.begin(),
                      original.begin() + static_cast<ptrdiff_t>(dataEnd)));
    CHECK_EQ(data.size(), original.size() +
                              std::stoul(check.get("0.datasize")));

    // As Apple's codesign on macOS 26 signs them: one CodeDirectory of
    // version 0x20100 with SHA-256, one hash for all of the data, six
    // special slots and an empty requirement set.
    CHECK_EQ(check.get("0.slots"), "0,2,65536");
    CHECK_EQ(check.get("0.cd0.version"), "131328");
    CHECK_EQ(check.get("0.cd0.hash_type"), "2");
    CHECK_EQ(check.get("0.cd0.flags"), "2");
    CHECK_EQ(check.get("0.cd0.ncode"), "1");
    CHECK_EQ(check.get("0.cd0.nspecial"), "6");
    CHECK_EQ(check.get("0.cd0.page_size"), "0");
    CHECK_EQ(check.get("0.requirements"), "fade0c010000000c00000000");
    CHECK_EQ(check.get("0.cd0.identifier"),
             "image-" + check.get("0.identification"));
  }
}

TEST("options for disk images") {
  sign::Options options;
  options.hasPageSize = true;
  options.pageSize = 4096;
  options.hashTypes = {signature::HashTypeSHA1, signature::HashTypeSHA256};
  options.hasFlags = true;
  options.flags = signature::FlagRuntime | signature::FlagForceKill;
  options.prefix = "com.example.";
  harness::SignatureCheck check =
      signAndCheck("mid.dmg", "mid.dmg", options);
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.slots"), "0,2,4096,65536");
  CHECK_EQ(check.get("0.cd0.hash_type"), "1");
  CHECK_EQ(check.get("0.cd1.hash_type"), "2");
  CHECK_EQ(check.get("0.cd0.page_size"), "4096");
  CHECK_EQ(check.get("0.cd0.ncode"), "25");
  CHECK_EQ(check.get("0.cd0.identifier"), "com.example.mid");
  // A runtime flag, but no runtime version: the CodeDirectory stays at
  // version 0x20100.
  CHECK_EQ(check.get("0.cd0.flags"), "66050");
  CHECK_EQ(check.get("0.cd1.version"), "131328");
}

TEST("entitlements of disk images") {
  // Apple's codesign on macOS 26 leaves them out unless it is forced.
  sign::Options options;
  options.hasEntitlements = true;
  options.entitlements = Entitlements;
  harness::SignatureCheck check =
      signAndCheck("small.dmg", "small.dmg", options);
  CHECK_EQ(check.get("0.slots"), "0,2,65536");
  CHECK_EQ(check.get("0.cd0.nspecial"), "6");

  options.forceLibraryEntitlements = true;
  check = signAndCheck("small.dmg", "small.dmg", options);
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.slots"), "0,2,5,7,65536");
  CHECK_EQ(check.get("0.cd0.nspecial"), "7");
}

TEST("sign a signed disk image again") {
  sign::Options options;
  options.identifier = "first";
  options.hasFlags = true;
  options.flags = signature::FlagForceKill;
  util::Bytes data = readImage("small.dmg");
  const size_t size = data.size();
  std::string error;
  REQUIRE(sign::signDiskImage(data, "small.dmg", options, error));

  util::Bytes again = data;
  CHECK(!sign::signDiskImage(again, "small.dmg", sign::Options(), error));
  CHECK_EQ(error, "is already signed");

  // The new signature replaces the old one, and the identifier derived
  // from the trailer stays the same.
  sign::Options force;
  force.force = true;
  REQUIRE(sign::signDiskImage(again, "small.dmg", force, error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/again.dmg", util::toString(again)));
  harness::SignatureCheck check =
      harness::checkSignature(ut::tmpDir() + "/again.dmg");
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.dataoff"), std::to_string(size - udif::TrailerSize));
  CHECK_EQ(check.get("0.cd0.flags"), "2");
  CHECK_EQ(check.get("0.cd0.identifier"),
           "small-" + check.get("0.identification"));

  force.preserve = sign::PreserveIdentifier | sign::PreserveFlags;
  again = data;
  REQUIRE(sign::signDiskImage(again, "small.dmg", force, error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/again.dmg", util::toString(again)));
  check = harness::checkSignature(ut::tmpDir() + "/again.dmg");
  CHECK_EQ(check.get("0.cd0.identifier"), "first");
  CHECK_EQ(check.get("0.cd0.flags"), "514");
}

TEST("an offset without a signature cuts the image") {
  // Apple's codesign on macOS 26 takes the offset of an unsigned image as
  // the end of its data and puts the signature there.
  const harness::SignatureCheck check =
      signAndCheck("offset.dmg", "offset.dmg", sign::Options());
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.dataoff"), "1000");
  CHECK_EQ(check.get("0.cd0.code_limit"), "1000");
}
