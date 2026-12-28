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


// The command line (src/program/options.h).

#include <string>
#include <vector>

#include "program/options.h"
#include "test-framework/test.h"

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
       "-verbose", "-parallelizeTargets", "-showBuildTimingSummary", "build",
       "clean"},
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
  CHECK(options.showBuildTimingSummary);
  CHECK(!options.list);
  REQUIRE(options.actions.size() == 2u);
  CHECK_EQ(options.actions[1], "clean");
}

TEST("build settings on the command line") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions(
      {"FOO=bar", "OTHER_CFLAGS=-DCLI=1 $(inherited)", "EMPTY=",
       "A[arch=x86_64]=x", "1X-Y=2", "=1", "FOO=$(inherited) 2", "-list"},
      options, error));
  // The last value of a setting counts, "=1" is ignored, and there are no
  // conditions (all measured).
  REQUIRE(options.settings.size() == 5u);
  CHECK_EQ(options.settings[0].first, "FOO");
  CHECK_EQ(options.settings[0].second, "$(inherited) 2");
  CHECK_EQ(options.settings[1].second, "-DCLI=1 $(inherited)");
  CHECK_EQ(options.settings[2].second, "");
  CHECK_EQ(options.settings[3].first, "A");
  CHECK_EQ(options.settings[3].second, "x86_64]=x");
  CHECK_EQ(options.settings[4].first, "1X-Y");
  CHECK(options.list);
}

TEST("errors on the command line") {
  CHECK_EQ(parseError({"-foo"}), "invalid option '-foo'");
  CHECK_EQ(parseError({"-project"}),
           "option '-project' requires an argument");
  CHECK_EQ(parseError({"-jobs", "0"}), "invalid number of jobs '0'");
  CHECK_EQ(parseError({"-jobs", "x"}), "invalid number of jobs 'x'");
  CHECK_EQ(parseError({"-n", "build"}), "ok");
}

TEST("unknown actions are kept for the program to report") {
  // Apple's xcodebuild reports them after the invocation line.
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions({"build", "frobnicate"}, options, error));
  REQUIRE(options.actions.size() == 2u);
  CHECK_EQ(options.actions[1], "frobnicate");
  CHECK(program::isAction("build"));
  CHECK(!program::isAction("frobnicate"));
}

TEST("options that exclude or require each other") {
  // The messages of Apple's xcodebuild 26.6, with its two spaces in the
  // one about workspaces.
  const auto check = [](const std::vector<std::string> &args) {
    program::Options options;
    std::string error;

    if (!program::parseOptions(args, options, error))
      return "parse error: " + error;

    return program::checkOptions(options, error) ? std::string("ok") : error;
  };

  CHECK_EQ(check({"-project", "a", "-workspace", "b", "-scheme", "s"}),
           "The -project and -workspace options cannot be used together.");
  CHECK_EQ(check({"-target", "a", "-alltargets"}),
           "You cannot specify -alltargets and also specify individual "
           "targets.");
  CHECK_EQ(check({"-scheme", "s", "-target", "a"}),
           "You cannot specify both a scheme and targets.");
  CHECK_EQ(check({"-scheme", "s", "-alltargets"}),
           "You cannot specify both a scheme and -alltargets.");
  CHECK_EQ(check({"-workspace", "w", "-showBuildSettings"}),
           "If you specify a workspace then you must also specify a "
           "scheme.  Use -list to see the schemes in this workspace.");
  CHECK_EQ(check({"-workspace", "w", "-list"}), "ok");
  CHECK_EQ(check({"-derivedDataPath", "dd"}),
           "The flag -scheme, -testProductsPath, or -xctestrun is required "
           "when specifying -derivedDataPath.");
  CHECK_EQ(check({"-derivedDataPath", "dd", "-scheme", "s"}), "ok");
}

TEST("the options for the sandboxes of SwiftPM") {
  program::Options options;
  std::string error;
  const std::string name = "-IDEPackageSupportDisableManifestSandbox";
  REQUIRE(program::parseOptions({"build"}, options, error));
  CHECK(!options.disableManifestSandbox);

  for (const char *value : {"YES", "1", "true"}) {
    REQUIRE(program::parseOptions({name + "=" + value}, options, error));
    CHECK(options.disableManifestSandbox);
  }

  REQUIRE(program::parseOptions({name, "YES", "build"}, options, error));
  CHECK(options.disableManifestSandbox);
  REQUIRE(options.actions.size() == 1u);

  for (const char *value : {"=NO", "=0", "="}) {
    REQUIRE(program::parseOptions({name + value}, options, error));
    CHECK(!options.disableManifestSandbox);
  }

  // The other sandbox is that of plugins.
  REQUIRE(program::parseOptions(
      {"-IDEPackageSupportDisablePluginExecutionSandbox=YES"}, options,
      error));
  CHECK(!options.disableManifestSandbox);
}
