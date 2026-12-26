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


// -showdestinations. The text is that of Apple's xcodebuild 27.3 without the
// devices.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/test.h"

namespace {

ut::RunResult run(const std::string &project,
                  const std::vector<std::string> &args) {
  std::vector<std::string> command = {"-project", project + ".xcodeproj"};
  command.insert(command.end(), args.begin(), args.end());
  return harness::runProgram(command, harness::projectDir(project),
                             {"PATH=" + harness::makeFakeSDKs() +
                              ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("showdestinations: the platforms of the scheme that have an SDK") {
  ut::RunResult result = run("tool", {"-scheme", "tool", "-showdestinations"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "\n\n\tDestinations compatible with the \"tool\" scheme:\n"
                 "\t\t{ platform:macOS, name:Any Mac }\n\n");

  // The fake SDKs have no iOS simulator.
  result = run("ios-app", {"-scheme", "ios-app", "-showdestinations"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "scheme:\n\t\t{ platform:iOS, id:dvtdevice-DVTiPhonePlace"
                 "holder-iphoneos:placeholder, name:Any iOS Device }\n\n");
}

TEST("showdestinations: needs a scheme") {
  const ut::RunResult result = run("tool", {"-showdestinations"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "xcodebuild: error: -showdestinations requires "
                             "a workspace and scheme.");
}
