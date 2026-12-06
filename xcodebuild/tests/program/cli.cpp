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



// Errors of the command line, with the messages and exit codes that Apple's
// xcodebuild 26.6 printed for the same calls.

#include <string>

#include "framework/files.h"
#include "framework/test.h"
#include "harness/program.h"

TEST("an invalid option prints the error and the usage") {
  const ut::RunResult result =
      harness::runXcodebuild({"-foo"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err, "xcodebuild: error: invalid option '-foo'\n"
                             "\n"
                             "Usage: xcodebuild [-project <projectname>] ");
}

TEST("an option without its argument") {
  const ut::RunResult result =
      harness::runXcodebuild({"-project"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err,
                 "xcodebuild: error: option '-project' requires an "
                 "argument\n\nUsage: ");
}

TEST("options that exclude each other") {
  ut::RunResult result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-alltargets", "-target", "tool",
       "-showBuildSettings"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err,
                 "xcodebuild: error: You cannot specify -alltargets and also "
                 "specify individual targets.\n");

  result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-scheme", "tool", "-target", "tool",
       "-showBuildSettings"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err, "xcodebuild: error: You cannot specify both a "
                             "scheme and targets.\n");
}

TEST("no project in the directory") {
  // -list and -showBuildSettings also look for workspaces, a build does not.
  ut::RunResult result = harness::runXcodebuild({"-list"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, "xcodebuild: error: The directory " +
                                 ut::tmpDir() +
                                 " does not contain an Xcode project, "
                                 "workspace or package.\n");

  result = harness::runXcodebuild({"-showBuildSettings"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, "does not contain an Xcode project, workspace "
                             "or package.\n");

  result = harness::runXcodebuild({});
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, "xcodebuild: error: The directory " +
                                 ut::tmpDir() +
                                 " does not contain an Xcode project.\n");
}

TEST("several projects in the directory") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/a.xcodeproj/project.pbxproj", ""));
  REQUIRE(ut::writeFile(dir + "/b.xcodeproj/project.pbxproj", ""));

  for (const char *option : {"-list", "-showBuildSettings"}) {
    const ut::RunResult result = harness::runXcodebuild({option});
    CHECK_EQ(result.exitCode, 78);
    CHECK_CONTAINS(result.err,
                   "xcodebuild: error: The directory " + dir +
                       " contains 2 projects, including multiple projects "
                       "with the current extension (.xcodeproj). Specify "
                       "the project to use with the -project option.\n");
  }
}
