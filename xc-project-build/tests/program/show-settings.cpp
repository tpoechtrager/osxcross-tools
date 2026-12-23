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


// -showBuildSettings of the xcodebuild program. The expected output is that
// of Apple's xcodebuild 26.6 for the tool project, with the paths of the
// Mac replaced; settings that this xcodebuild does not have yet are not
// checked.

#include <string>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult showSettings(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runXcodebuild(args, harness::projectDir("tool"),
                                {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("-showBuildSettings of a target") {
  const ut::RunResult result =
      showSettings({"-project", "tool.xcodeproj", "-target", "tool",
                    "-configuration", "Debug", "-showBuildSettings"});
  const std::string dir = harness::projectDir("tool");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out.substr(0, result.out.find("    ACTION")),
           "Command line invocation:\n"
           "    " + harness::xcodebuildPath() +
               " -project tool.xcodeproj -target tool -configuration Debug "
               "-showBuildSettings\n"
               "\n"
               "Build settings for action build and target tool:\n");
  CHECK_CONTAINS(result.out, "\n    ACTION = build\n"
                             "    AD_HOC_CODE_SIGNING_ALLOWED = YES\n");
  CHECK_CONTAINS(result.out, "\n    ALWAYS_SEARCH_USER_PATHS = NO\n"
                             "    ARCHS = arm64 x86_64\n");
  CHECK_CONTAINS(result.out,
                 "\n    BUILT_PRODUCTS_DIR = " + dir + "/build/Debug\n");
  CHECK_CONTAINS(result.out, "\n    GCC_PREPROCESSOR_DEFINITIONS = DEBUG=1 \n");
  CHECK_CONTAINS(result.out, "\n    VERSION_INFO_STRING = \"@(#)PROGRAM:tool "
                             " PROJECT:tool-\"\n");
  const std::string end = "\n    arch = undefined_arch\n"
                          "    variant = normal\n"
                          "\n";
  REQUIRE(result.out.size() > end.size());
  CHECK_EQ(result.out.substr(result.out.size() - end.size()), end);
}

TEST("settings from the command line, -sdk and -arch") {
  const ut::RunResult result = showSettings(
      {"-project", "tool.xcodeproj", "-target", "tool", "-configuration",
       "Debug", "FOO=bar", "OTHER_CFLAGS=-DCLI=1 $(inherited)", "-sdk",
       "macosx", "-arch", "x86_64", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\n\nBuild settings from command line:\n"
                             "    ARCHS = x86_64\n"
                             "    FOO = bar\n"
                             "    OTHER_CFLAGS = -DCLI=1 $(inherited)\n"
                             "    SDKROOT = macosx26.5\n"
                             "\n"
                             "Build settings for action build and target "
                             "tool:\n");
  CHECK_CONTAINS(result.out, "\n    FOO = bar\n");
  CHECK_CONTAINS(result.out, "\n    OTHER_CFLAGS = -DCLI=1 \n");
  CHECK_CONTAINS(result.out, "\n    ARCHS = x86_64\n");
}

TEST("-showBuildSettings -json") {
  const ut::RunResult result =
      showSettings({"-project", "tool.xcodeproj", "-target", "tool",
                    "-configuration", "Release", "-showBuildSettings",
                    "-json"});
  CHECK_EQ(result.exitCode, 0);
  const std::string start = "[\n"
                            "  {\n"
                            "    \"action\" : \"build\",\n"
                            "    \"buildSettings\" : {\n"
                            "      \"ACTION\" : \"build\",\n";
  CHECK_EQ(result.out.substr(0, start.size()), start);
  const std::string end = "\n    },\n"
                          "    \"target\" : \"tool\"\n"
                          "  }\n"
                          "]\n";
  REQUIRE(result.out.size() > end.size());
  CHECK_EQ(result.out.substr(result.out.size() - end.size()), end);
  CHECK_CONTAINS(result.out, "\n      \"CONFIGURATION\" : \"Release\",\n");
}

TEST("-alltargets, -scheme and the default target") {
  ut::RunResult result = showSettings(
      {"-project", "tool.xcodeproj", "-alltargets", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Build settings for action build and target "
                             "tool:\n");
  CHECK_CONTAINS(result.out, "\n    CONFIGURATION = Release\n");

  result = showSettings({"-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\n    CONFIGURATION = Release\n");

  result = showSettings(
      {"-project", "tool.xcodeproj", "-scheme", "tool", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\n    CONFIGURATION = Debug\n");
  CHECK_CONTAINS(result.out, "/Library/Developer/Xcode/DerivedData/tool-");
  CHECK_CONTAINS(result.out, "/Build/Products/Debug\n");
}

TEST("errors of -showBuildSettings") {
  ut::RunResult result = showSettings(
      {"-target", "nope", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, "xcodebuild: error: The project 'tool.xcodeproj' "
                       "does not contain a target named 'nope'.\n");

  result = showSettings({"-scheme", "nope", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err,
           "xcodebuild: error: The project named \"tool\" does not contain a "
           "scheme named \"nope\". The \"-list\" option can be used to find "
           "the names of the schemes in the project.\n");

}

TEST("a configuration that the project does not have") {
  // Measured: the default configuration of the project, with a warning
  // without -scheme, and also with -scheme instead of the scheme's Debug.
  ut::RunResult result =
      showSettings({"-configuration", "nope", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "--- xcodebuild: WARNING: Configuration nope is not "
                       "in the project. Building default configuration.\n"
                       "\n");
  CHECK_CONTAINS(result.out, "\n    CONFIGURATION = Release\n");

  result = showSettings({"-scheme", "tool", "-configuration", "nope",
                         "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK_CONTAINS(result.out, "\n    CONFIGURATION = Release\n");
}
