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



// -list and the schemes of the schemes, multi-target and cli-sort projects.
// The expected output is that of Apple's xcodebuild 26.6 for the same
// projects, with the path of the program in the invocation line replaced.

#include <string>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string invocation(const std::string &arguments) {
  return "Command line invocation:\n    " + harness::programPath() + " " +
         arguments + "\n\n";
}

} // unnamed namespace

TEST("schemes: -list has shared and automatic schemes in one sorted list") {
  const ut::RunResult result = harness::runProgram(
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
  const ut::RunResult result = harness::runProgram(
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

TEST("schemes: a target that does not exist is left out") {
  // As Apple's xcodebuild 27.3 does it.
  harness::copyProject("schemes");
  const std::string dir = ut::tmpDir() + "/schemes";
  const std::string missing =
      "<BuildActionEntry buildForRunning='YES'><BuildableReference "
      "BlueprintName='gone' ReferencedContainer='container:schemes.xcodeproj'/>"
      "</BuildActionEntry>";
  const std::string beta =
      "<BuildActionEntry buildForRunning='YES'><BuildableReference "
      "BlueprintName='beta' ReferencedContainer='container:schemes.xcodeproj'/>"
      "</BuildActionEntry>";
  const std::string path = dir + "/schemes.xcodeproj/xcshareddata/xcschemes/";
  REQUIRE(ut::writeFile(path + "Some.xcscheme",
                        "<Scheme><BuildAction><BuildActionEntries>" + missing +
                            beta + "</BuildActionEntries></BuildAction>"
                                   "</Scheme>"));
  REQUIRE(ut::writeFile(path + "None.xcscheme",
                        "<Scheme><BuildAction><BuildActionEntries>" + missing +
                            "</BuildActionEntries></BuildAction></Scheme>"));

  const ut::RunResult some = harness::runProgram(
      {"-project", "schemes.xcodeproj", "-scheme", "Some",
       "-showBuildSettings"},
      dir);
  CHECK_EQ(some.exitCode, 0);
  CHECK_CONTAINS(some.out, "and target beta:\n");

  const ut::RunResult none = harness::runProgram(
      {"-project", "schemes.xcodeproj", "-scheme", "None", "analyze"}, dir);
  CHECK(none.exitCode != 0);
  CHECK_CONTAINS(none.err, "Scheme None is not currently configured for the "
                           "analyze action.");
}

TEST("schemes: the code coverage of the test action") {
  // Which actions it applies to was measured with Apple's xcodebuild 27.3.
  harness::copyProject("schemes");
  const std::string dir = ut::tmpDir() + "/schemes";
  REQUIRE(ut::writeFile(
      dir + "/schemes.xcodeproj/xcshareddata/xcschemes/Cov.xcscheme",
      "<Scheme><BuildAction><BuildActionEntries><BuildActionEntry "
      "buildForRunning='YES' buildForArchiving='YES' "
      "buildForAnalyzing='YES'><BuildableReference "
      "BlueprintName='beta' "
      "ReferencedContainer='container:schemes.xcodeproj'/>"
      "</BuildActionEntry></BuildActionEntries></BuildAction>"
      "<TestAction codeCoverageEnabled='YES'/></Scheme>"));
  const struct {
    std::vector<std::string> args;
    bool coverage;
  } cases[] = {
      {{}, true},
      {{"analyze"}, true},
      {{"archive"}, false},
      {{"install"}, false},
      {{"CLANG_COVERAGE_MAPPING=NO"}, false},
  };

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    ut::Context context("case " + std::to_string(i));
    std::vector<std::string> args = {"-project", "schemes.xcodeproj",
                                     "-scheme", "Cov", "-showBuildSettings"};
    args.insert(args.end(), cases[i].args.begin(), cases[i].args.end());
    const ut::RunResult result = harness::runProgram(args, dir);
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.out.find(" CLANG_COVERAGE_MAPPING = YES\n") !=
                 std::string::npos,
             cases[i].coverage);
  }

  // A test plan that Xcode creates has coverage, if there are testables.
  const std::string testables =
      "<Testables><TestableReference skipped='YES'><BuildableReference "
      "BlueprintName='gone' "
      "ReferencedContainer='container:schemes.xcodeproj'/>"
      "</TestableReference></Testables>";
  const struct {
    std::string testables;
    bool coverage;
  } plans[] = {{testables, true}, {"", false}};

  for (size_t i = 0; i < 2; ++i) {
    ut::Context context("test plan " + std::to_string(i));
    REQUIRE(ut::writeFile(
        dir + "/schemes.xcodeproj/xcshareddata/xcschemes/Plan.xcscheme",
        "<Scheme><BuildAction><BuildActionEntries><BuildActionEntry "
        "buildForRunning='YES'><BuildableReference BlueprintName='beta' "
        "ReferencedContainer='container:schemes.xcodeproj'/>"
        "</BuildActionEntry></BuildActionEntries></BuildAction>"
        "<TestAction shouldAutocreateTestPlan='YES' "
        "codeCoverageEnabled='NO'>" +
            plans[i].testables + "</TestAction></Scheme>"));
    const ut::RunResult result = harness::runProgram(
        {"-project", "schemes.xcodeproj", "-scheme", "Plan",
         "-showBuildSettings"},
        dir);
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.out.find(" CLANG_COVERAGE_MAPPING = YES\n") !=
                 std::string::npos,
             plans[i].coverage);
  }
}

TEST("multi-target: -list keeps the targets in the order of the project") {
  const ut::RunResult result = harness::runProgram(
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
  const ut::RunResult result = harness::runProgram(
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
