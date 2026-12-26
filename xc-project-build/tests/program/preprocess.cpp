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


// INFOPLIST_PREPROCESS: the steps of Xcode 27.3 (Preprocess for each
// architecture, MergeInfoPlistFile for a bundle).

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult run(const std::string &dir,
                  const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeToolchain();
  return harness::runProgram(args, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("the preprocessor runs over the Info.plist of each architecture") {
  const std::string dir = harness::copyProject("preprocess");
  const ut::RunResult result = run(dir, {"-target", "App", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  const std::string temp = dir + "/build/preprocess.build/Release/App.build";

  for (const char *arch : {"arm64", "x86_64"}) {
    CHECK_CONTAINS(result.out, std::string("Preprocess ") + temp + "/normal/" +
                                   arch + "/Preprocessed-Info.plist " + dir +
                                   "/Info.plist (in target 'App'");
    CHECK_CONTAINS(result.out,
                   std::string("-target ") + arch + "-apple-macos");
  }

  CHECK_CONTAINS(result.out, "xcrun clang -E -P -x c -Wno-trigraphs");
  CHECK_CONTAINS(result.out, "-traditional -DGREETING\\=hello -include "
                             "prefix.h ");
  CHECK_CONTAINS(result.out, "builtin-mergeInfoPlist " + temp +
                                 "/Preprocessed-Info.plist " + temp +
                                 "/normal/arm64/Preprocessed-Info.plist");
  CHECK_CONTAINS(result.out, "builtin-infoPlistUtility " + temp +
                                 "/Preprocessed-Info.plist");
}

TEST("the preprocessed Info.plist is the one of the product") {
  const std::string dir = harness::copyProject("preprocess");
  const ut::RunResult result = run(dir, {"-target", "App"});
  CHECK_EQ(result.exitCode, 0);
  std::string plist;
  REQUIRE(ut::readFile(dir + "/build/Release/App.app/Contents/Info.plist",
                       plist));
  CHECK_CONTAINS(plist, "<string>hello</string>");

  // A change of the prefix header preprocesses again.
  const ut::RunResult second = run(dir, {"-target", "App"});
  CHECK(second.out.find("Preprocess ") == std::string::npos);
}

TEST("the Info.plist section of a tool is preprocessed, without merging") {
  const std::string dir = harness::copyProject("preprocess");
  const ut::RunResult result = run(dir, {"-target", "Tool", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(result.out.find("MergeInfoPlistFile") == std::string::npos);
  CHECK_CONTAINS(result.out, "builtin-infoPlistUtility " + dir +
                                 "/build/preprocess.build/Release/Tool.build/"
                                 "normal/x86_64/Preprocessed-Info.plist");
}
