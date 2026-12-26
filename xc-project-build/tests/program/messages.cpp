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

// Builds that would leave something out say so: an error before the first
// step when the product would be missing or not work, else a warning.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir("unsupported"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("a product type that cannot be built is an error") {
  const ut::RunResult result = runIn({"-target", "UITests"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: the product type "
                 "'com.apple.product-type.bundle.ui-testing' is not supported "
                 "(in target 'UITests' from project 'unsupported')\n");
  CHECK(!ut::pathExists(harness::projectDir("unsupported") + "/build"));
}

TEST("a legacy target is an error") {
  const ut::RunResult result = runIn({"-target", "Make"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: legacy targets, which run an external "
                             "build tool, are not supported (in target "
                             "'Make' from project 'unsupported')\n");
}

TEST("phases and files that are left out give a warning") {
  const ut::RunResult result = runIn({"-target", "Phases", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  const std::string dir = harness::projectDir("unsupported");
  CHECK_CONTAINS(result.out, "warning: the Rez build phase is not run, its "
                             "files are not built, such as " +
                                 dir + "/types.r (in target 'Phases'");
  CHECK_CONTAINS(result.out, "warning: the AppleScript build phase is not run");
  CHECK_CONTAINS(result.out,
                 "warning: the Copy Files phase 'Copy Odd' has an unknown "
                 "destination (dstSubfolderSpec 99), its files are not copied");
  CHECK_CONTAINS(result.out, "warning: " + dir +
                                 "/data.in is copied as it is, the build rule "
                                 "'Data rule' is not run");
  CHECK_CONTAINS(result.out,
                 "warning: " + dir +
                     "/logo.icon: "
                     "folder.iconcomposer.icon is not compiled, it is "
                     "copied as it is (in target 'Phases'");
}

TEST("Swift packages give a warning, XCFrameworks are an error") {
  const ut::RunResult packages = runIn({"-target", "Phases", "-dry-run"});
  CHECK_CONTAINS(packages.out,
                 "warning: Swift packages are not supported, these products "
                 "are not built or linked: Algorithms (in target 'Phases'");

  const ut::RunResult xcframework = runIn({"-target", "XCFramework"});
  CHECK_EQ(xcframework.exitCode, 65);
  CHECK_CONTAINS(xcframework.out, "error: XCFrameworks are not supported: " +
                                      harness::projectDir("unsupported") +
                                      "/Lib.xcframework");
}

TEST("scheme actions that are not run give a warning") {
  const ut::RunResult result =
      runIn({"-scheme", "Phases", "-dry-run", "-derivedDataPath",
             ut::tmpDir() + "/dd"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "xcodebuild: warning: the pre-action 'Generate' "
                             "of the scheme 'Phases' is not run\n");
  CHECK_CONTAINS(result.err, "xcodebuild: warning: the post-action 'Upload' "
                             "of the scheme 'Phases' is not run\n");
}
