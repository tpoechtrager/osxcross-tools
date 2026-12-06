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

// Bundles through the command line.

#include "framework/files.h"
#include "framework/test.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "util/file.h"

TEST("sign, verify, display and unsign an app") {
  const std::string app = harness::makeMacApp();
  ut::RunResult result =
      harness::runCodesign({"-s", "-", "--deep", "-v", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, app + ": signed app bundle with Mach-O thin "
                                   "(arm64) [com.example.app]\n");

  result = harness::runCodesign({"--verify", "--deep", "-vv", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, app + ": valid on disk\n" + app +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-dv", app});
  CHECK_CONTAINS(result.err, "/App.app/Contents/MacOS/App\n"
                             "Identifier=com.example.app\n"
                             "Format=app bundle with Mach-O thin (arm64)\n");
  CHECK_CONTAINS(result.err, "Info.plist entries=2\n");
  CHECK_CONTAINS(result.err, "Sealed Resources version=2 rules=13 files=6\n");

  result = harness::runCodesign({"-s", "-", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": is already signed\n");

  REQUIRE(ut::writeFile(app + "/Contents/Resources/a.txt", "x"));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": a sealed resource is missing or invalid\n"
                             "file modified: " +
                           util::getRealPath(app) +
                           "/Contents/Resources/a.txt\n");

  result = harness::runCodesign({"--remove-signature", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature"));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.err, app + ": code object is not signed at all\n"
                              "In architecture: arm64\n");
}

TEST("a framework is signed in its current version") {
  harness::makeMacApp();
  const std::string framework =
      ut::tmpDir() + "/App.app/Contents/Frameworks/Lib.framework";
  ut::RunResult result = harness::runCodesign({"-s", "-", framework});
  CHECK_EQ(result.exitCode, 0);
  CHECK(ut::pathExists(framework + "/Versions/A/_CodeSignature/"
                                   "CodeResources"));
  result = harness::runCodesign({"-dv", framework});
  CHECK_CONTAINS(result.err, "Format=bundle with Mach-O thin (arm64)\n");

  result = harness::runCodesign(
      {"-v", "--bundle-version", "B", framework});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, framework + ": bundle format unrecognized, invalid, "
                                   "or unsuitable\n");
}

TEST("a directory that is not a bundle") {
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/plain"));
  const ut::RunResult result =
      harness::runCodesign({"-s", "-", ut::tmpDir() + "/plain"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, ut::tmpDir() + "/plain: bundle format unrecognized, "
                                      "invalid, or unsuitable\n");
}
