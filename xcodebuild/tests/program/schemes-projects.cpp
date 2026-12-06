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



// -list and the schemes of the schemes, multi-target and cli-sort projects.
// The expected output is that of Apple's xcodebuild 26.6 for the same
// projects, with the path of the program in the invocation line replaced.

#include <string>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/test.h"

namespace {

std::string invocation(const std::string &arguments) {
  return "Command line invocation:\n    " + harness::xcodebuildPath() + " " +
         arguments + "\n\n";
}

} // unnamed namespace

TEST("schemes: -list has shared and automatic schemes in one sorted list") {
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "schemes.xcodeproj", "-list"},
      harness::projectDir("schemes"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out,
           invocation("-project schemes.xcodeproj -list") +
               "Information about project \"schemes\":\n"
               "    Targets:\n"
               "        alpha\n"
               "        beta\n"
               "        gamma\n"
               "\n"
               "    Build Configurations:\n"
               "        Debug\n"
               "        Release\n"
               "\n"
               "    If no build configuration is specified and -scheme is "
               "not passed then \"Release\" is used.\n"
               "\n"
               "    Schemes:\n"
               "        All\n"
               "        alpha\n"
               "        beta\n"
               "        gamma\n"
               "        GammaOnly\n"
               "        Mixed\n"
               "        NoImplicit\n"
               "\n");
}

TEST("schemes: -list -json") {
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "schemes.xcodeproj", "-list", "-json"},
      harness::projectDir("schemes"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "    \"schemes\" : [\n"
                             "      \"All\",\n"
                             "      \"alpha\",\n"
                             "      \"beta\",\n"
                             "      \"gamma\",\n"
                             "      \"GammaOnly\",\n"
                             "      \"Mixed\",\n"
                             "      \"NoImplicit\"\n"
                             "    ],\n");
}

TEST("schemes: the settings of a scheme come from its actions") {
  const std::vector<std::string> project = {"-project", "schemes.xcodeproj",
                                            "-scheme"};
  std::vector<std::string> args = project;
  args.push_back("alpha");
  harness::SettingsResult result = harness::showBuildSettings("schemes", args);
  REQUIRE(result.run.exitCode == 0);
  CHECK_EQ(result.targets().size(), 1u);
  CHECK_EQ(result.get("alpha", "CONFIGURATION"), "Debug");
  CHECK_EQ(result.get("alpha", "ONLY_ACTIVE_ARCH"), "YES");

  // The launch action of All uses Release, and it builds three targets.
  args = project;
  args.push_back("All");
  result = harness::showBuildSettings("schemes", args);
  REQUIRE(result.run.exitCode == 0);
  CHECK_EQ(result.targets().size(), 3u);
  CHECK_EQ(result.get("alpha", "CONFIGURATION"), "Release");
  CHECK_EQ(result.get("gamma", "ONLY_ACTIVE_ARCH"), "NO");

  // Mixed builds beta for running and alpha for the other actions; only the
  // target for running is shown.
  args = project;
  args.push_back("Mixed");
  result = harness::showBuildSettings("schemes", args);
  REQUIRE(result.run.exitCode == 0);
  CHECK_EQ(result.targets().size(), 1u);
  CHECK_EQ(result.get("beta", "PRODUCT_NAME"), "beta");
  CHECK_EQ(result.get("beta", "CONFIGURATION"), "Debug");

  args = project;
  args.push_back("GammaOnly");
  result = harness::showBuildSettings("schemes", args);
  CHECK_EQ(result.targets().size(), 1u);
  CHECK_EQ(result.get("gamma", "CONFIGURATION"), "Debug");
}

TEST("multi-target: -list keeps the targets in the order of the project") {
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "multi-target.xcodeproj", "-list", "-json"},
      harness::projectDir("multi-target"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out,
           "{\n"
           "  \"project\" : {\n"
           "    \"configurations\" : [\n"
           "      \"Debug\",\n"
           "      \"Release\"\n"
           "    ],\n"
           "    \"name\" : \"multi-target\",\n"
           "    \"schemes\" : [\n"
           "      \"App\",\n"
           "      \"Core\",\n"
           "      \"Util\"\n"
           "    ],\n"
           "    \"targets\" : [\n"
           "      \"Util\",\n"
           "      \"Core\",\n"
           "      \"App\"\n"
           "    ]\n"
           "  }\n"
           "}\n");
}

TEST("cli-sort: schemes are sorted without regard to case") {
  const ut::RunResult result = harness::runXcodebuild(
      {"-list"}, harness::projectDir("cli-sort"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "    Targets:\n"
                             "        b\n"
                             "        A\n"
                             "        a\n"
                             "        B\n"
                             "        c1\n"
                             "        C2\n");
  CHECK_CONTAINS(result.out, "    Schemes:\n"
                             "        a\n"
                             "        A\n"
                             "        b\n"
                             "        B\n"
                             "        c1\n"
                             "        C2\n"
                             "\n");
}
