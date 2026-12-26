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

// Signing, verifying and displaying disk images with the codesign program,
// compared with what Apple's codesign on macOS 26 wrote and printed for
// the same images.

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/certificates.h"
#include "harness/csverify.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string sha256Of(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return util::toHex(crypto::hash(crypto::SHA256, util::toBytes(content)));
}

} // unnamed namespace

TEST("disk images signed as Apple's codesign signs them") {
  // The SHA-256 of the files that Apple's codesign on macOS 26 wrote for
  // these images and commands. The names go into the identifiers.
  struct Case {
    const char *image, *as;
    std::vector<std::string> args;
    const char *sha256;
  } cases[] = {
      {"small.dmg", "small-adhoc.dmg", {"-s", "-"},
       "bad77bab6a4b2f711e6fc6c613fd6c9766b133d26d698ac874180255070a27c5"},
      {"mid.dmg", "mid-adhoc.dmg", {"-s", "-"},
       "a9866812ede44c06bce3129971368e7a794e98b1b35996eee431139a2f4f7f55"},
      {"small.dmg", "small-sha1.dmg",
       {"-s", "-", "--digest-algorithm=sha1,sha256"},
       "7a721665f27691961345df45b2bc06f3b63387866b128870bffa920d42f22d3b"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.as);
    const std::string path = harness::copyDiskImage(c.image, c.as);
    std::vector<std::string> args = c.args;
    args.push_back(path);
    const ut::RunResult result = harness::runCodesign(args);
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, c.args.size() > 2
                             ? "warning: signing with SHA1 will be deprecated "
                               "soon. Please remove `sha1` from the "
                               "`--digest-algorithm=sha1` code signing flag.\n"
                             : "");
    CHECK_EQ(sha256Of(path), c.sha256);
    CHECK(harness::checkSignature(path).isValid());
  }
}

TEST("sign a disk image again") {
  const std::string path =
      harness::copyDiskImage("small.dmg", "small-adhoc.dmg");
  // Apple's codesign on macOS 26 reports the format and the identifier of
  // the image before it signs it.
  ut::RunResult result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": signed  []\n");

  result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": is already signed\n");

  // Apple's codesign on macOS 26 wrote this file for -f -i.
  result = harness::runCodesign(
      {"-f", "-s", "-", "-i", "com.example.again", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           path + ": replacing existing signature\n" + path +
               ": signed disk image [small-adhoc-"
               "7be6fe9026f1656f3a726b0d02cb918f8e22b70c]\n");
  CHECK_EQ(sha256Of(path),
           "83aebd05e07e36ea5e4e365cff388e891884a0c022489430d443a63f0bb1a023");
}

TEST("damaged disk images") {
  const std::string path = harness::copyDiskImage("small.dmg");
  std::string data;
  REQUIRE(ut::readFile(path, data));
  // A length of a signature that ends before the trailer.
  data[data.size() - 512 + 311] = 8;
  REQUIRE(ut::writeFile(path, data));

  const ut::RunResult result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": disk image format unrecognized, invalid, "
                              "or unsuitable\n");
}

TEST("display and verify a signed disk image") {
  const std::string path =
      harness::copyDiskImage("small.dmg", "small-adhoc.dmg");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);

  // The lines of Apple's codesign on macOS 26 for the same file.
  ut::RunResult result = harness::runCodesign({"-dvvvv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err.substr(result.err.find('\n') + 1),
           "Identifier=small-adhoc-7be6fe9026f1656f3a726b0d02cb918f8e22b70c\n"
           "Format=disk image\n"
           "CodeDirectory v=20100 size=325 flags=0x2(adhoc) hashes=1+6 "
           "location=embedded\n"
           "Hash type=sha256 size=32\n"
           "CandidateCDHash sha256=a6f69991c2be8c26684a7bfa6640a995efbbfc9b\n"
           "CandidateCDHashFull sha256=a6f69991c2be8c26684a7bfa6640a995efbbfc"
           "9b5f69b47fa151296de4be7d5b\n"
           "Hash choices=sha256\n"
           "CMSDigest=a6f69991c2be8c26684a7bfa6640a995efbbfc9b5f69b47fa151296"
           "de4be7d5b\n"
           "CMSDigestType=2\n"
           "Page size=none\n"
           "CDHash=a6f69991c2be8c26684a7bfa6640a995efbbfc9b\n"
           "Signature=adhoc\n"
           "Info.plist=not bound\n"
           "TeamIdentifier=not set\n"
           "Sealed Resources=none\n"
           "Internal requirements count=0 size=12\n"
           "Total signatures=1\n"
           "Chosen signature=1\n");
  CHECK_CONTAINS(result.err, "Executable=");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out,
           "# designated => cdhash H\"a6f69991c2be8c26684a7bfa6640a995efbbfc9b"
           "\"\n");

  result = harness::runCodesign({"-v", "--strict", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-v", "-R=identifier x", path});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, "test-requirement: code failed to satisfy specified "
                       "code requirement(s)\n");

  // Apple's codesign cannot remove it.
  result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": operation inapplicable or not supported "
                              "for this type of code\n");
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("changed and unsigned disk images") {
  // The messages of Apple's codesign on macOS 26.
  const std::string path = harness::copyDiskImage("small.dmg");
  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  result = harness::runCodesign({"-dv", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(path, data));
  data[100] ^= 1;
  REQUIRE(ut::writeFile(path, data));
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid signature (code or signature have "
                              "been modified)\n");
}

TEST("disk images with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyDiskImage("mid.dmg", "image.dmg");
  ut::RunResult result =
      harness::runCodesign({"-s", pki.identityPEM, path});
  REQUIRE(result.exitCode == 0);

  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK(check.isValid());
  // No suffix for signatures with a certificate.
  CHECK_EQ(check.get("0.cd0.identifier"), "image");
  CHECK_EQ(check.get("0.cd0.flags"), "0");

  result = harness::runCodesign({"-v", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err, "Format=disk image\n");
  CHECK_CONTAINS(result.err,
                 "Authority=Developer ID Application: Test (TEAM123456)\n");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_CONTAINS(result.out,
                 "designated => identifier image and certificate root = ");

  std::string data;
  REQUIRE(ut::readFile(path, data));
  data[data.size() - 600] ^= 1;
  REQUIRE(ut::writeFile(path, data));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
}
