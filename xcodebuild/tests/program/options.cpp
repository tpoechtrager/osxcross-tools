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


// The command line (src/program/options.h).

#include <string>
#include <vector>

#include "framework/test.h"
#include "program/options.h"

namespace {

std::string parseError(const std::vector<std::string> &args) {
  program::Options options;
  std::string error;

  if (program::parseOptions(args, options, error))
    return "ok";

  return error;
}

} // unnamed namespace

TEST("options with values, repeated options and flags") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions(
      {"-project", "tool.xcodeproj", "-target", "a", "-target", "b",
       "-configuration", "Debug", "-sdk", "macosx", "-arch", "x86_64",
       "-arch", "arm64", "-xcconfig", "x.xcconfig", "-derivedDataPath", "dd",
       "-jobs", "4", "-showBuildSettings", "-json", "-dry-run", "-quiet",
       "-verbose", "-parallelizeTargets", "build", "clean"},
      options, error));
  CHECK_EQ(options.project, "tool.xcodeproj");
  REQUIRE(options.targets.size() == 2u);
  CHECK_EQ(options.targets[1], "b");
  CHECK_EQ(options.configuration, "Debug");
  CHECK_EQ(options.sdk, "macosx");
  REQUIRE(options.archs.size() == 2u);
  CHECK_EQ(options.archs[0], "x86_64");
  CHECK_EQ(options.xcconfig, "x.xcconfig");
  CHECK_EQ(options.derivedDataPath, "dd");
  CHECK_EQ(options.jobs, 4);
  CHECK(options.showBuildSettings);
  CHECK(options.json);
  CHECK(options.dryRun);
  CHECK(options.quiet);
  CHECK(options.verbose);
  CHECK(!options.list);
  REQUIRE(options.actions.size() == 2u);
  CHECK_EQ(options.actions[1], "clean");
}

TEST("build settings on the command line") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions(
      {"FOO=bar", "OTHER_CFLAGS=-DCLI=1 $(inherited)", "EMPTY=",
       "A[arch=x86_64]=x", "-list"},
      options, error));
  REQUIRE(options.settings.size() == 4u);
  CHECK_EQ(options.settings[0].first, "FOO");
  CHECK_EQ(options.settings[0].second, "bar");
  CHECK_EQ(options.settings[1].second, "-DCLI=1 $(inherited)");
  CHECK_EQ(options.settings[2].second, "");
  CHECK_EQ(options.settings[3].first, "A[arch=x86_64]");
  CHECK(options.list);
}

TEST("errors on the command line") {
  CHECK_EQ(parseError({"-foo"}), "invalid option '-foo'");
  // The messages of -project, -alltargets with -target and -scheme with
  // -target are those of Apple's xcodebuild.
  CHECK_EQ(parseError({"-project"}),
           "option '-project' requires an argument");
  CHECK_EQ(parseError({"-jobs", "0"}), "invalid number of jobs '0'");
  CHECK_EQ(parseError({"-jobs", "x"}), "invalid number of jobs 'x'");
  CHECK_EQ(parseError({"frobnicate"}), "Unknown build action 'frobnicate'.");
  CHECK_EQ(parseError({"1X=2"}), "Unknown build action '1X=2'.");
  CHECK_EQ(parseError({"-project", "a", "-workspace", "b"}),
           "The -project and -workspace options cannot be used together.");
  CHECK_EQ(parseError({"-target", "a", "-alltargets"}),
           "You cannot specify -alltargets and also specify individual "
           "targets.");
  CHECK_EQ(parseError({"-scheme", "s", "-target", "a"}),
           "You cannot specify both a scheme and targets.");
  CHECK_EQ(parseError({"-scheme", "s", "-alltargets"}),
           "You cannot specify both a scheme and targets.");
  CHECK_EQ(parseError({"-n", "build"}), "ok");
}
