/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/



// -showBuildSettings of the xcconfig project: .xcconfig files for the
// project and the target, #include, conditions, modifiers and -xcconfig.
// The expected values are those that Apple's xcodebuild 26.6 printed for
// this project.

#include <string>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

harness::SettingsResult showXCConfig(const std::string &configuration,
                                     std::vector<std::string> args =
                                         std::vector<std::string>()) {
  std::vector<std::string> all = {"-project", "xcconfig.xcodeproj", "-target",
                                  "xcconfig", "-configuration",
                                  configuration};
  all.insert(all.end(), args.begin(), args.end());
  return harness::showBuildSettings("xcconfig", all);
}

} // unnamed namespace

TEST("xcconfig: values from the included files and the target") {
  const harness::SettingsResult debug = showXCConfig("Debug");
  REQUIRE(debug.run.exitCode == 0);
  CHECK_EQ(debug.get("BASE_VALUE"), "base");
  CHECK_EQ(debug.get("PROJECT_VALUE"), "base-project");
  CHECK_EQ(debug.get("TARGET_VALUE"), "base-project-target");
  CHECK_EQ(debug.get("NESTED"), "base-project/debug");
  CHECK_EQ(debug.get("CUSTOM_LIST"), "a b c");
  CHECK_EQ(debug.get("OTHER_CFLAGS"),
           "-DFROM_BASE=1 -DFROM_PROJECT=1 -DFROM_TARGET=1");
}

TEST("xcconfig: the last matching condition wins") {
  const harness::SettingsResult debug = showXCConfig("Debug");
  const harness::SettingsResult release = showXCConfig("Release");
  CHECK_EQ(debug.get("MY_DEFINE"), "debug");
  CHECK_EQ(release.get("MY_DEFINE"), "macos");
  CHECK_EQ(debug.get("MY_CFG"), "debug");
  CHECK_EQ(release.get("MY_CFG"), "release");

  // [config=Debug] comes after [sdk=iphoneos*], so -sdk does not change it.
  const harness::SettingsResult ios =
      showXCConfig("Debug", {"-sdk", "iphoneos"});
  CHECK_EQ(ios.get("MY_DEFINE"), "debug");
}

TEST("xcconfig: arch conditions are not applied") {
  CHECK_EQ(showXCConfig("Debug").get("MY_ARCH"), "default");
  CHECK_EQ(showXCConfig("Debug", {"-arch", "arm64"}).get("MY_ARCH"),
           "default");
}

TEST("xcconfig: modifiers") {
  const harness::SettingsResult result = showXCConfig("Debug");
  CHECK_EQ(result.get("UPPER"), "HELLO WORLD");
  CHECK_EQ(result.get("LOWER"), "hello world");
  CHECK_EQ(result.get("QUOTED"), "Hello\\ World");
  CHECK_EQ(result.get("RFC"), "Hello-World");
  CHECK_EQ(result.get("C99"), "Hello_World");
  CHECK_EQ(result.get("DEFAULTED"), "fallback");
}

TEST("xcconfig: a reference with an invalid name hides the setting") {
  // BASENAME = $(SRCROOT/foo.txt:base) is not in Apple's output.
  CHECK_EQ(showXCConfig("Debug").get("BASENAME"), "<undefined>");
}

TEST("xcconfig: HEADER_SEARCH_PATHS has the products' include first") {
  const std::string dir = harness::projectDir("xcconfig");
  CHECK_EQ(showXCConfig("Debug").get("HEADER_SEARCH_PATHS"),
           dir + "/build/Debug/include " + dir + "/inc");
  CHECK_EQ(showXCConfig("Release").get("HEADER_SEARCH_PATHS"),
           dir + "/build/Release/include " + dir + "/inc");
}

TEST("xcconfig: OTHER_LDFLAGS with an empty $(inherited)") {
  CHECK_EQ(showXCConfig("Debug").get("OTHER_LDFLAGS"), " -ObjC");
}

TEST("xcconfig: -xcconfig overrides the files of the project") {
  const harness::SettingsResult result =
      showXCConfig("Debug", {"-xcconfig", "extra.xcconfig"});
  REQUIRE(result.run.exitCode == 0);
  CHECK_CONTAINS(result.run.out,
                 "Build settings from configuration file 'extra.xcconfig':\n"
                 "    EXTRA_VALUE = from-extra\n"
                 "    OTHER_CFLAGS = $(inherited) -DFROM_EXTRA=1\n"
                 "    PROJECT_VALUE = overridden-by-extra\n"
                 "\n"
                 "Build settings for action build and target xcconfig:\n");
  CHECK_EQ(result.get("EXTRA_VALUE"), "from-extra");
  CHECK_EQ(result.get("PROJECT_VALUE"), "overridden-by-extra");
  CHECK_EQ(result.get("TARGET_VALUE"), "overridden-by-extra-target");
  CHECK_EQ(result.get("NESTED"), "overridden-by-extra/debug");
  CHECK_EQ(result.get("OTHER_CFLAGS"),
           "-DFROM_BASE=1 -DFROM_PROJECT=1 -DFROM_TARGET=1 -DFROM_EXTRA=1");
}

TEST("xcconfig: the block of -xcconfig is sorted and evaluated") {
  // Measured with p-include, p-cond and p-hash of the modifiers project:
  // the settings sorted by name, a setting with only conditional lines
  // empty, and no block if a line is not an assignment.
  const std::string dir = harness::copyProject("xcconfig");
  REQUIRE(ut::writeFile(dir + "/inc.xcconfig", "X_INC = from-include\n"));
  REQUIRE(ut::writeFile(dir + "/p.xcconfig",
                        "#include \"inc.xcconfig\"\nP_ONE = 1\n"
                        "P_SDK[sdk=macosx*] = mac\n"));
  ut::RunResult result = harness::runXcodebuild(
      {"-project", "xcconfig.xcodeproj", "-target", "xcconfig",
       "-showBuildSettings", "-xcconfig", "p.xcconfig"},
      dir);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "\n\nBuild settings from configuration file 'p.xcconfig':\n"
                 "    P_ONE = 1\n"
                 "    P_SDK = \n"
                 "    X_INC = from-include\n"
                 "\n"
                 "Build settings for action build and target xcconfig:\n");

  REQUIRE(ut::writeFile(dir + "/h.xcconfig",
                        "P_ONE = 1\n   # hash line\nP_TWO = 2\n"));
  result = harness::runXcodebuild(
      {"-project", "xcconfig.xcodeproj", "-target", "xcconfig",
       "-showBuildSettings", "-xcconfig", "h.xcconfig"},
      dir);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "Build settings from configuration file");
  CHECK_CONTAINS(result.out, "\n    P_TWO = 2\n");
  CHECK_EQ(result.err,
           "Ignoring configuration file 'h.xcconfig' because it could not "
           "be loaded.\n\tReason: File could not be parsed due to an error: "
           "String '# hash line' isn't a valid build setting assignment\n");
}

TEST("xcconfig: a missing -xcconfig file is ignored") {
  // Measured: exit code 0 and no message.
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "xcconfig.xcodeproj", "-target", "xcconfig",
       "-showBuildSettings", "-xcconfig", "nope.xcconfig"},
      harness::projectDir("xcconfig"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK_NOT_CONTAINS(result.out, "Build settings from configuration file");
}
