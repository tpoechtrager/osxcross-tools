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

// -enableAddressSanitizer and the other sanitizer options. The precedence
// was measured with Apple's xcodebuild 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(std::vector<std::string> args) {
  args.insert(args.begin(), {"-project", "tool.xcodeproj", "-dry-run"});
  return harness::runProgram(args, harness::projectDir("tool"),
                             {"PATH=" + harness::makeFakeSDKs() +
                              ":/usr/bin:/bin"});
}

bool has(const ut::RunResult &result, const std::string &text) {
  return result.out.find(text) != std::string::npos;
}

} // unnamed namespace

TEST("sanitizers: the options turn them on") {
  const ut::RunResult result =
      build({"-enableAddressSanitizer", "YES",
             "-enableUndefinedBehaviorSanitizer", "yes"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(has(result, "-fsanitize\\=address"));
  CHECK(has(result, "-fsanitize\\=undefined"));
  CHECK(!has(result, "-fsanitize\\=thread"));
  CHECK(has(result, "Objects-normal-asan-ubsan"));

  CHECK(has(build({"-enableThreadSanitizer", "YES"}),
            "-fsanitize\\=thread"));
}

TEST("sanitizers: a setting of the command line and -xcconfig wins") {
  CHECK(!has(build({"-enableAddressSanitizer", "YES",
                    "ENABLE_ADDRESS_SANITIZER=NO"}),
             "-fsanitize"));
  CHECK(has(build({"-enableAddressSanitizer", "NO",
                   "ENABLE_ADDRESS_SANITIZER=YES"}),
            "-fsanitize\\=address"));

  const std::string file = ut::tmpDir() + "/asan.xcconfig";
  REQUIRE(ut::writeFile(file, "ENABLE_ADDRESS_SANITIZER = YES\n"));
  CHECK(has(build({"-xcconfig", file, "-enableAddressSanitizer", "NO"}),
            "-fsanitize\\=address"));
}

TEST("sanitizers: an option overrides the project") {
  const std::string dir = harness::copyProject("tool");
  const std::string project = dir + "/tool.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(project, text));

  for (size_t at = 0;
       (at = text.find("buildSettings = {", at)) != std::string::npos;
       at += 1)
    text.insert(at + 17, " ENABLE_ADDRESS_SANITIZER = YES;");

  REQUIRE(ut::writeFile(project, text));
  const std::vector<std::string> env = {"PATH=" + harness::makeFakeSDKs() +
                                        ":/usr/bin:/bin"};
  const std::vector<std::string> args = {"-project", "tool.xcodeproj",
                                         "-dry-run"};
  CHECK(has(harness::runProgram(args, dir, env), "-fsanitize\\=address"));

  std::vector<std::string> off = args;
  off.insert(off.end(), {"-enableAddressSanitizer", "NO"});
  CHECK(!has(harness::runProgram(off, dir, env), "-fsanitize"));
}

TEST("sanitizers: -showBuildSettings does not show the options") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-showBuildSettings",
       "-enableAddressSanitizer", "YES"},
      harness::projectDir("tool"),
      {"PATH=" + harness::makeFakeSDKs() + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(!has(result, "ENABLE_ADDRESS_SANITIZER = YES"));
}

TEST("sanitizers: an argument other than YES and NO") {
  const ut::RunResult result = build({"-enableThreadSanitizer", "foo"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "xcodebuild: error: The flag "
                             "-threadSanitizerEnabled must be supplied with "
                             "an argument YES or NO");

  const ut::RunResult missing = build({"-enableAddressSanitizer"});
  CHECK_EQ(missing.exitCode, 64);
  CHECK_CONTAINS(missing.err,
                 "option '-enableAddressSanitizer' requires an argument");
}
