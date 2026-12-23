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

#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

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

TEST("errors after the options are read come after the invocation line") {
  // Apple's xcodebuild prints "Command line invocation:" first for these
  // (exit codes 65 and 66). Errors of the options themselves, and the
  // JSON output, have no such line.
  const std::string invocation =
      "Command line invocation:\n    " + harness::xcodebuildPath();

  ut::RunResult result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-target", "nope"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out,
           invocation + " -project tool.xcodeproj -target nope\n\n");
  CHECK_EQ(result.err, "xcodebuild: error: The project 'tool.xcodeproj' does "
                       "not contain a target named 'nope'.\n");

  result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-scheme", "nope"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out,
           invocation + " -project tool.xcodeproj -scheme nope\n\n");
  CHECK_EQ(result.err,
           "xcodebuild: error: The project named \"tool\" does not contain a "
           "scheme named \"nope\". The \"-list\" option can be used to find "
           "the names of the schemes in the project.\n");

  result = harness::runXcodebuild({"-project", "nope.xcodeproj", "-list"},
                                  harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.out,
           invocation + " -project nope.xcodeproj -list\n\n");
  CHECK_EQ(result.err, "xcodebuild: error: 'nope.xcodeproj' does not "
                       "exist.\n");

  result = harness::runXcodebuild({"-workspace", "nope.xcworkspace", "-list"},
                                  harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.err, "xcodebuild: error: 'nope.xcworkspace' does not "
                       "exist.\n");

  result = harness::runXcodebuild({"-list"});
  CHECK_EQ(result.out, invocation + " -list\n\n");

  result = harness::runXcodebuild({"-project", "nope.xcodeproj", "-list",
                                   "-json"},
                                  harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.out, "");
}

TEST("an SDK that no platform has") {
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-target", "tool", "-sdk", "nope",
       "-showBuildSettings"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "xcodebuild: error: SDK \"nope\" cannot be located.\n");
}

TEST("an unknown build action comes after the invocation line") {
  // Measured with frobnicate: exit code 65.
  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "build", "frobnicate"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out, "Command line invocation:\n    " +
                           harness::xcodebuildPath() +
                           " -project tool.xcodeproj build frobnicate\n\n");
  CHECK_EQ(result.err,
           "xcodebuild: error: Unknown build action 'frobnicate'.\n");
}

TEST("a workspace in the directory") {
  // Measured with the workspace project: -scheme uses the workspace, also
  // for a build; without -scheme it cannot be used.
  ut::RunResult result = harness::runXcodebuild(
      {"-scheme", "App", "-showBuildSettings"},
      harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Build settings for action build and target "
                             "App:\n");

  result = harness::runXcodebuild({"-showBuildSettings"},
                                  harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, "xcodebuild: error: Unable to open workspace "
                       "'ws.xcworkspace', and no scheme name was provided.\n");

  result = harness::runXcodebuild({"-scheme", "App", "-dry-run"},
                                  harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "(in target 'App' from project 'App')");

  // A build without -scheme does not see the workspace (measured with a
  // directory that has only a workspace).
  result = harness::runXcodebuild({"-dry-run"},
                                  harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, " does not contain an Xcode project.\n");

  // The options are checked before the invocation line.
  result = harness::runXcodebuild(
      {"-workspace", "ws.xcworkspace", "-showBuildSettings"},
      harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "xcodebuild: error: If you specify a workspace then "
                       "you must also specify a scheme.  Use -list to see "
                       "the schemes in this workspace.\n");
}
