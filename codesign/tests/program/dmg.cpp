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

// Signing disk images with the codesign program, compared with what Apple's
// codesign on macOS 26 wrote for the same images.

#include "crypto/crypto.h"
#include "framework/files.h"
#include "framework/test.h"
#include "harness/csverify.h"
#include "harness/program.h"
#include "util/bytes.h"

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
    CHECK_EQ(result.err, "");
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
