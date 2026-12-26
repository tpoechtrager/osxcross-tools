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



// Errors of the command line, with the messages and exit codes that Apple's
// xcodebuild 26.6 printed for the same calls.

#include <string>

#include <unistd.h>

#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("an invalid option prints the error and the usage") {
  const ut::RunResult result =
      harness::runProgram({"-foo"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err, "xcodebuild: error: invalid option '-foo'\n"
                             "\n"
                             "Usage: xc-project-build [-project "
                             "<projectname>] ");
}

TEST("run through the link, the output names xcodebuild") {
  const std::string dir = harness::projectDir("tool");
  ut::RunResult result =
      harness::runProgram({"-foo"}, dir, {}, harness::linkPath());
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "Usage: xcodebuild [-project <projectname>] ");
  // The continuation lines start below the first option.
  CHECK_CONTAINS(result.err, "\n                  [<option>]");

  result = harness::runProgram({"-project", "tool.xcodeproj", "frobnicate"},
                               dir, {}, harness::linkPath());
  CHECK_EQ(result.out, "Command line invocation:\n    " + harness::linkPath() +
                           " -project tool.xcodeproj frobnicate\n\n");

  // A link to the link, as a user may make it.
  const std::string other = ut::tmpDir() + "/xcodebuild";
  REQUIRE(symlink(harness::linkPath().c_str(), other.c_str()) == 0);
  result = harness::runProgram({"-project", "tool.xcodeproj", "frobnicate"},
                               dir, {}, other);
  CHECK_EQ(result.out, "Command line invocation:\n    " + harness::linkPath() +
                           " -project tool.xcodeproj frobnicate\n\n");

  // Found in the PATH.
  result = harness::runProgram(
      {"-c", "xcodebuild -project tool.xcodeproj frobnicate"}, dir,
      {"PATH=" + ut::tmpDir() + ":/usr/bin:/bin"}, "/bin/sh");
  CHECK_EQ(result.out, "Command line invocation:\n    " + harness::linkPath() +
                           " -project tool.xcodeproj frobnicate\n\n");
}

TEST("--version prints the same through the link; -version is Apple's") {
  const std::string dir = harness::projectDir("tool");

  for (const std::string &program :
       {harness::programPath(), harness::linkPath()}) {
    ut::RunResult result =
        harness::runProgram({"--version"}, dir, {}, program);
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.out, "OSXCross xc-project-build unknown commit "
                         "(built unknown)\n");
    CHECK_EQ(result.err, "");
  }

  const ut::RunResult result = harness::runProgram({"-version"}, dir);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Xcode ");
}

TEST("an option without its argument") {
  const ut::RunResult result =
      harness::runProgram({"-project"}, harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err,
                 "xcodebuild: error: option '-project' requires an "
                 "argument\n\nUsage: ");
}

TEST("options that exclude each other") {
  ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-alltargets", "-target", "tool",
       "-showBuildSettings"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err,
                 "xcodebuild: error: You cannot specify -alltargets and also "
                 "specify individual targets.\n");

  result = harness::runProgram(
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
  ut::RunResult result = harness::runProgram({"-list"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, "xcodebuild: error: The directory " +
                                 ut::tmpDir() +
                                 " does not contain an Xcode project, "
                                 "workspace or package.\n");

  result = harness::runProgram({"-showBuildSettings"});
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, "does not contain an Xcode project, workspace "
                             "or package.\n");

  result = harness::runProgram({});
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
    const ut::RunResult result = harness::runProgram({option});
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
      "Command line invocation:\n    " + harness::programPath();

  ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-target", "nope"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out,
           invocation + " -project tool.xcodeproj -target nope\n\n");
  CHECK_EQ(result.err, "xcodebuild: error: The project 'tool.xcodeproj' does "
                       "not contain a target named 'nope'.\n");

  result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-scheme", "nope"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out,
           invocation + " -project tool.xcodeproj -scheme nope\n\n");
  CHECK_EQ(result.err,
           "xcodebuild: error: The project named \"tool\" does not contain a "
           "scheme named \"nope\". The \"-list\" option can be used to find "
           "the names of the schemes in the project.\n");

  result = harness::runProgram({"-project", "nope.xcodeproj", "-list"},
                               harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.out,
           invocation + " -project nope.xcodeproj -list\n\n");
  CHECK_EQ(result.err, "xcodebuild: error: 'nope.xcodeproj' does not "
                       "exist.\n");

  result = harness::runProgram({"-workspace", "nope.xcworkspace", "-list"},
                               harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.err, "xcodebuild: error: 'nope.xcworkspace' does not "
                       "exist.\n");

  result = harness::runProgram({"-list"});
  CHECK_EQ(result.out, invocation + " -list\n\n");

  result = harness::runProgram({"-project", "nope.xcodeproj", "-list",
                                "-json"},
                               harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_EQ(result.out, "");
}

TEST("an SDK that no platform has") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-target", "tool", "-sdk", "nope",
       "-showBuildSettings"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "xcodebuild: error: SDK \"nope\" cannot be located.\n");
}

TEST("an unknown build action comes after the invocation line") {
  // Measured with frobnicate: exit code 65.
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "build", "frobnicate"},
      harness::projectDir("tool"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.out, "Command line invocation:\n    " +
                           harness::programPath() +
                           " -project tool.xcodeproj build frobnicate\n\n");
  CHECK_EQ(result.err,
           "xcodebuild: error: Unknown build action 'frobnicate'.\n");
}

TEST("a workspace in the directory") {
  // Measured with the workspace project: -scheme uses the workspace, also
  // for a build; without -scheme it cannot be used.
  ut::RunResult result = harness::runProgram(
      {"-scheme", "App", "-showBuildSettings"},
      harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Build settings for action build and target "
                             "App:\n");

  result = harness::runProgram({"-showBuildSettings"},
                               harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, "xcodebuild: error: Unable to open workspace "
                       "'ws.xcworkspace', and no scheme name was provided.\n");

  result = harness::runProgram({"-scheme", "App", "-dry-run"},
                               harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "(in target 'App' from project 'App')");

  // A build without -scheme does not see the workspace (measured with a
  // directory that has only a workspace).
  result = harness::runProgram({"-dry-run"},
                               harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 66);
  CHECK_CONTAINS(result.err, " does not contain an Xcode project.\n");

  // The options are checked before the invocation line.
  result = harness::runProgram(
      {"-workspace", "ws.xcworkspace", "-showBuildSettings"},
      harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "xcodebuild: error: If you specify a workspace then "
                       "you must also specify a scheme.  Use -list to see "
                       "the schemes in this workspace.\n");
}

TEST("the usage names the options that work") {
  const ut::RunResult result = harness::runProgram({"-nonsense"});

  for (const char *option :
       {"-project", "-workspace", "-scheme", "-target", "-alltargets",
        "-configuration", "-sdk", "-arch", "-destination", "-xcconfig",
        "-derivedDataPath", "-jobs", "-quiet", "-dry-run", "-list", "-json",
        "-showBuildSettings"}) {
    ut::Context context(option);
    CHECK_CONTAINS(result.err, option);
  }
}
