/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// An iOS app with a watch app (tests/projects/watch-app). The SDKs of the
// targets are those of Xcode 27.3 for such a project.

#include <pwd.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::string &dir, std::vector<std::string> args) {
  const std::string bin = harness::makeFakeToolchain();
  // An archive gives the products to the user.
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return harness::runProgram(
      args, dir,
      {"PATH=" + bin + ":/usr/bin:/bin", std::string("USER=") + user->pw_name});
}

} // unnamed namespace

TEST("an archive of an app with a watch app") {
  const std::string dir = harness::copyProject("watch-app");
  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const ut::RunResult result =
      runIn(dir, {"-scheme", "Host", "-destination", "generic/platform=iOS",
                  "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath",
                  archive, "CODE_SIGNING_ALLOWED=NO", "archive"});
  CHECK_EQ(result.exitCode, 0);

  const std::string app = archive + "/Products/Applications/Host.app";
  CHECK(ut::pathExists(app + "/Host"));
  CHECK(ut::pathExists(app + "/Watch/Watch.app/Watch"));
  CHECK(ut::pathExists(app + "/Watch/Watch.app/Info.plist"));
  // The watch app is not installed by itself.
  CHECK(!ut::pathExists(archive + "/Products/Applications/Watch.app"));

  std::string plist;
  REQUIRE(ut::readFile(app + "/Watch/Watch.app/Info.plist", plist));
  CHECK_CONTAINS(plist, "MinimumOSVersion~ipad");

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "arm64_32-apple-watchos10.0");
  CHECK_CONTAINS(log, "arm64-apple-watchos10.0");
  CHECK_CONTAINS(log, "arm64-apple-ios17.0");
  CHECK_NOT_CONTAINS(log, "arm64_32-apple-ios");
}

TEST("a library for the iOS and the watch app is an error") {
  const std::string dir = harness::copyProject("watch-app");
  const ut::RunResult result =
      runIn(dir, {"-scheme", "Both", "-destination", "generic/platform=iOS",
                  "-derivedDataPath", ut::tmpDir() + "/dd", "-dry-run"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err,
                 "target 'Common' is built for iphoneos and cannot be used by "
                 "the targets for watchos that depend on it.");
}
