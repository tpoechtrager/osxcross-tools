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


// -list and -list -json of the xc-project-build program. The expected output is
// that of Apple's xcodebuild 26.6 for the same projects, with the path of
// the program in the invocation line replaced.

#include <string>
#include <vector>

#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("-list of a project without scheme files") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-list"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out,
           "Command line invocation:\n"
           "    " + harness::programPath() +
               " -project tool.xcodeproj -list\n"
               "\n"
               "Information about project \"tool\":\n"
               "    Targets:\n"
               "        tool\n"
               "\n"
               "    Build Configurations:\n"
               "        Debug\n"
               "        Release\n"
               "\n"
               "    If no build configuration is specified and -scheme is "
               "not passed then \"Release\" is used.\n"
               "\n"
               "    Schemes:\n"
               "        tool\n"
               "\n");
}

TEST("-list -json of a project") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-list", "-json"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out,
           "{\n"
           "  \"project\" : {\n"
           "    \"configurations\" : [\n"
           "      \"Debug\",\n"
           "      \"Release\"\n"
           "    ],\n"
           "    \"name\" : \"tool\",\n"
           "    \"schemes\" : [\n"
           "      \"tool\"\n"
           "    ],\n"
           "    \"targets\" : [\n"
           "      \"tool\"\n"
           "    ]\n"
           "  }\n"
           "}\n");
}

TEST("the project in the current directory") {
  const ut::RunResult result =
      harness::runProgram({"-list", "-json"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\"name\" : \"tool\"");
}

TEST("arguments with spaces are quoted in the invocation line") {
  const ut::RunResult result = harness::runProgram(
      {"-list", "OTHER_CFLAGS=-DCLI=1 $(inherited)"},
      harness::projectDir("tool"));
  CHECK_CONTAINS(result.out,
                 " -list \"OTHER_CFLAGS=-DCLI=1 $(inherited)\"\n\n");
}

TEST("the invocation line quotes empty arguments, quotes and backslashes") {
  // Plain: '$' and '=' do not need quotes. Quoted: spaces, tabs, quotes
  // and backslashes, which get a backslash themselves.
  const ut::RunResult result = harness::runProgram(
      {"-list", "A=$B", "C=", "D=a\tb", "E=q\"x", "F=b\\s", "G=it's", ""},
      harness::projectDir("tool"));
  CHECK_CONTAINS(result.out,
                 " -list A=$B C= \"D=a\tb\" \"E=q\\\"x\" \"F=b\\\\s\" "
                 "\"G=it's\" \"\"\n\n");
}

TEST("shared schemes and a workspace") {
  const std::string dir = ut::tmpDir();
  const std::string scheme =
      "<Scheme><BuildAction><BuildActionEntries/></BuildAction></Scheme>";
  REQUIRE(ut::writeFile(dir + "/ws.xcworkspace/contents.xcworkspacedata",
                        "<Workspace version='1.0'>"
                        "<FileRef location='group:tool/tool.xcodeproj'/>"
                        "</Workspace>"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          dir + "/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  REQUIRE(ut::writeFile(dir + "/ws.xcworkspace/xcshareddata/xcschemes/"
                              "Everything.xcscheme",
                        scheme));

  ut::RunResult result = harness::runProgram(
      {"-workspace", "ws.xcworkspace", "-list"}, dir);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Information about workspace \"ws\":\n"
                             "    Schemes:\n"
                             "        Everything\n"
                             "        tool\n"
                             "\n");

  result = harness::runProgram(
      {"-workspace", "ws.xcworkspace", "-list", "-json"}, dir);
  CHECK_EQ(result.out, "{\n"
                       "  \"workspace\" : {\n"
                       "    \"name\" : \"ws\",\n"
                       "    \"schemes\" : [\n"
                       "      \"Everything\",\n"
                       "      \"tool\"\n"
                       "    ]\n"
                       "  }\n"
                       "}\n");
}

TEST("errors of the program") {
  ut::RunResult result = harness::runProgram({"-foo"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.err.substr(0, result.err.find("\n\nUsage")),
           "xcodebuild: error: invalid option '-foo'");
  CHECK_EQ(result.out, "");

  result = harness::runProgram({"-list"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.err, "xcodebuild: error: The directory " + ut::tmpDir() +
                           " does not contain an Xcode project, workspace "
                           "or package.\n");

  result = harness::runProgram({"-project", "none.xcodeproj", "-list"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.err,
           "xcodebuild: error: 'none.xcodeproj' does not exist.\n");

  REQUIRE(ut::writeFile(ut::tmpDir() + "/a.xcodeproj/project.pbxproj", "{"));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/b.xcodeproj/project.pbxproj", "{"));
  result = harness::runProgram({"-list"});
  CHECK_EQ(result.err, "xcodebuild: error: The directory " + ut::tmpDir() +
                           " contains 2 projects, including multiple "
                           "projects with the current extension "
                           "(.xcodeproj). Specify the project to use with "
                           "the -project option.\n");
  CHECK_EQ(result.exitCode, 78);

  result = harness::runProgram({"-project", "a.xcodeproj", "-list"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, "xcodebuild: error: " + ut::tmpDir() +
                           "/a.xcodeproj/project.pbxproj: line 1: expected "
                           "'}' before the end\n");
}

namespace {

// The unit-tests project with a scheme of the given test action.
ut::RunResult testPlans(const std::string &testAction,
                        const std::vector<std::string> &args) {
  const std::string dir = harness::copyProject("unit-tests");
  const std::string schemes =
      dir + "/unit-tests.xcodeproj/xcshareddata/xcschemes";
  REQUIRE(ut::makeDirs(schemes));
  REQUIRE(ut::writeFile(schemes + "/S.xcscheme",
                        "<Scheme version=\"1.7\"><BuildAction>"
                        "<BuildActionEntries><BuildActionEntry "
                        "buildForRunning=\"YES\"><BuildableReference "
                        "BlueprintIdentifier=\"7E8D673DE1E312596085C653\" "
                        "BlueprintName=\"Host\" ReferencedContainer="
                        "\"container:unit-tests.xcodeproj\"/>"
                        "</BuildActionEntry></BuildActionEntries>"
                        "</BuildAction>" + testAction + "</Scheme>"));
  std::vector<std::string> all = {"-scheme", "S", "-showTestPlans", "-quiet"};
  all.insert(all.end(), args.begin(), args.end());
  return harness::runProgram(all, dir);
}

} // unnamed namespace

TEST("-showTestPlans of a scheme with test plans") {
  const std::string action =
      "<TestAction buildConfiguration=\"Debug\"><TestPlans>"
      "<TestPlanReference reference=\"container:Second.xctestplan\"/>"
      "<TestPlanReference default=\"YES\" "
      "reference=\"container:Plans/First.xctestplan\"/>"
      "</TestPlans></TestAction>";
  const ut::RunResult text = testPlans(action, {});
  CHECK_EQ(text.exitCode, 0);
  CHECK_EQ(text.out, "Test plans associated with the scheme \"S\":\n"
                     "        Second\n"
                     "        First\n");
  CHECK_EQ(testPlans(action, {"-json"}).out,
           "{\n  \"testPlans\" : [\n    {\n      \"name\" : \"Second\"\n"
           "    },\n    {\n      \"name\" : \"First\"\n    }\n  ]\n}\n");
}

TEST("-showTestPlans of a scheme without test plans") {
  // Xcode creates a test plan of the scheme's name without a test action
  // and where the test action asks for it.
  for (const char *action :
       {"", "<TestAction shouldAutocreateTestPlan=\"YES\"/>"})
    CHECK_EQ(testPlans(action, {}).out,
             "Test plans associated with the scheme \"S\":\n        S\n");

  const std::string action = "<TestAction buildConfiguration=\"Debug\"/>";
  CHECK_EQ(testPlans(action, {}).out,
           "The scheme \"S\" is not configured to use test plans.\n");
  CHECK_EQ(testPlans(action, {"-json"}).out,
           "{\n  \"testPlans\" : null\n}\n");
}

TEST("-showTestPlans needs a scheme") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-showTestPlans"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "-showTestPlans requires a workspace and scheme.");
}
