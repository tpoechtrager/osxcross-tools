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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

// hdiutil verify on images of hdiutil create, whole and damaged.

#include <unistd.h>

#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

harness::Result verify(std::vector<std::string> args) {
  args.insert(args.begin(), "verify");
  return harness::runTool(args);
}

} // unnamed namespace

TEST("verify says whether the checksums of an image are right") {
  const std::string dir = ut::tmpDir() + "/verify";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/src"));
  REQUIRE(ut::writeFile(dir + "/src/file", std::string(100000, 'f')));
  REQUIRE(chdir(dir.c_str()) == 0);
  REQUIRE(harness::runTool({"create", "-quiet", "-srcfolder", "src", "ok"})
              .status == 0);

  harness::Result result = verify({"ok.dmg"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "hdiutil: verify: checksum of \"ok.dmg\" is VALID\n");
  result = verify({"-quiet", "ok.dmg"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");

  std::string image;
  REQUIRE(ut::readFile("ok.dmg", image));
  image[10] ^= 1;
  REQUIRE(ut::writeFile("bad.dmg", image));
  result = verify({"-quiet", "bad.dmg"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out,
           "hdiutil: verify: checksum of \"bad.dmg\" is INVALID\n");
  // The byte is in a compressed block.
  CHECK_CONTAINS(result.err, "hdiutil: verify failed - ");

  result = verify({"none.dmg"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "hdiutil: verify failed - ");
  CHECK_CONTAINS(result.err, "No such file or directory");
  result = verify({"src/file"});
  CHECK_CONTAINS(result.err, "image not recognized");
  CHECK_CONTAINS(verify({}).err, "image name parameter missing\nUsage: ");
  CHECK_CONTAINS(verify({"-bogus", "ok.dmg"}).err, "unknown option");
  CHECK_CONTAINS(verify({"a", "b"}).err, "only one image");
}
