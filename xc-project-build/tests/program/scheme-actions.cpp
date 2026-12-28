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


// Pre-actions and post-actions of schemes. Order, environment and the
// effect of failures are those of Xcode 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Run {
  ut::RunResult result;
  std::string actions; // what the scripts wrote
};

Run run(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeToolchain();
  const std::string dir = harness::copyProject("legacy");
  std::vector<std::string> all = args;
  all.insert(all.end(), {"-derivedDataPath", ut::tmpDir() + "/dd"});
  Run run;
  run.result = harness::runProgram(all, dir,
                                   {"PATH=" + bin + ":/usr/bin:/bin"});
  ut::readFile(dir + "/actions.log", run.actions);
  return run;
}

} // unnamed namespace

TEST("scheme actions run around the build with the target's settings") {
  const Run build = run({"-scheme", "Actions"});
  CHECK_EQ(build.result.exitCode, 0);
  CHECK_EQ(build.actions,
           "pre action=build setting=hello scheme=Actions script=Pre\n"
           "plain action= setting=unset scheme=Actions script=Plain\n"
           "post action=build setting=hello scheme=Actions script=Post\n");
  CHECK_CONTAINS(build.result.out, "Run pre-actions\n\nSchemeAction Pre ");
  CHECK_CONTAINS(build.result.out, "Run post-actions\n\nSchemeAction Post ");
  CHECK(build.result.out.find("ran pre") <
        build.result.out.find("ExternalBuildToolExecution"));
}

TEST("scheme actions run for clean") {
  const Run clean = run({"-scheme", "Actions", "clean"});
  CHECK_EQ(clean.result.exitCode, 0);
  CHECK_CONTAINS(clean.actions, "pre action=clean ");
  CHECK_CONTAINS(clean.actions, "post action=clean ");
}

TEST("scheme actions of an archive see ACTION=install") {
  const Run archive = run({"-scheme", "Actions", "archive", "-archivePath",
                           ut::tmpDir() + "/A"});
  CHECK_EQ(archive.result.exitCode, 0);
  CHECK_CONTAINS(archive.actions, "pre action=install ");
  CHECK_CONTAINS(archive.actions, "post action=install ");

  const Run headers = run({"-scheme", "Actions", "installhdrs"});
  CHECK_EQ(headers.result.exitCode, 0);
  CHECK_CONTAINS(headers.actions, "pre action=installhdrs ");
}

TEST("a failing pre-action stops the build after all pre-actions") {
  const Run build = run({"-scheme", "FailingPre"});
  CHECK_EQ(build.result.exitCode, 65);
  CHECK_CONTAINS(build.actions, "after action=build");
  CHECK(build.actions.find("post") == std::string::npos);
  CHECK(build.result.out.find("ExternalBuildToolExecution") ==
        std::string::npos);
  CHECK_CONTAINS(build.result.err,
                 "** BUILD FAILED **\n\n\nThe following build commands "
                 "failed:\n\tRun custom shell script 'Broken'\n(1 failure)\n");
}

TEST("the result of a failed pre-action names the action") {
  const Run install = run({"-scheme", "FailingPre", "install"});
  CHECK_EQ(install.result.exitCode, 65);
  CHECK_CONTAINS(install.result.err, "** INSTALL FAILED **");
}

TEST("a failing post-action fails the build") {
  const Run build = run({"-scheme", "FailingPost"});
  CHECK_EQ(build.result.exitCode, 65);
  CHECK_CONTAINS(build.actions, "next action=build");
  CHECK_CONTAINS(build.result.err, "Run custom shell script 'Bad'");
}

TEST("post-actions do not run after a failed build") {
  const Run build = run({"-scheme", "FailingBuild"});
  CHECK_EQ(build.result.exitCode, 65);
  CHECK_CONTAINS(build.actions, "pre action=build");
  CHECK(build.actions.find("post") == std::string::npos);
}

TEST("-dry-run lists the scheme actions without running them") {
  const Run build = run({"-scheme", "Actions", "-dry-run"});
  CHECK_EQ(build.result.exitCode, 0);
  CHECK_CONTAINS(build.result.out, "SchemeAction Pre ");
  CHECK_EQ(build.actions, "");
}

TEST("-showBuildTimingSummary with a scheme") {
  const Run build = run({"-scheme", "Actions", "-showBuildTimingSummary"});
  CHECK_EQ(build.result.exitCode, 0);
  const size_t summary = build.result.out.find("Build Timing Summary\n\n");
  REQUIRE(summary != std::string::npos);
  CHECK_CONTAINS(build.result.out.substr(summary),
                 "ExternalBuildToolExecution (1 task) | 0.");
  CHECK_CONTAINS(build.result.out.substr(summary), " seconds\n\n");
  CHECK(summary < build.result.out.find("** BUILD SUCCEEDED **"));

  const Run clean =
      run({"-scheme", "Actions", "clean", "-showBuildTimingSummary"});
  CHECK_CONTAINS(clean.result.out, "Build Timing Summary\n\n");

  const Run quiet =
      run({"-scheme", "Actions", "-quiet", "-showBuildTimingSummary"});
  CHECK_EQ(quiet.result.exitCode, 0);
  CHECK_NOT_CONTAINS(quiet.result.out, "Build Timing Summary");

  const Run target = run({"-target", "Actions", "-showBuildTimingSummary"});
  CHECK_NOT_CONTAINS(target.result.out, "Build Timing Summary");
}
