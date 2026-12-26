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


// Legacy targets (PBXLegacyTarget). What the tool gets is that of Xcode
// 27.3: ACTION is empty for a build and names the action otherwise, and
// empty arguments are left out.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Run {
  ut::RunResult result;
  std::string log; // what the build tool wrote
};

Run run(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeToolchain();
  const std::string dir = harness::copyProject("legacy");
  Run run;
  run.result = harness::runProgram(args, dir,
                                   {"PATH=" + bin + ":/usr/bin:/bin"});
  ut::readFile(dir + "/tool.log", run.log);
  return run;
}

} // unnamed namespace

TEST("a legacy target runs its build tool") {
  const Run build = run({"-target", "Make", "MY_FLAG=-v"});
  CHECK_EQ(build.result.exitCode, 0);
  CHECK_CONTAINS(build.result.out, "ExternalBuildToolExecution Make (in target "
                                   "'Make' from project 'legacy')\n");
  CHECK_CONTAINS(build.result.out, "/bin/sh tool.sh a\\ b -v\n");
  // The tool does not see the build settings without
  // passBuildSettingsInEnvironment.
  CHECK_EQ(build.log, "args=a b -v action= flag= setting=unset\n");
}

TEST("a legacy tool gets the build settings if the target says so") {
  const Run build = run({"-target", "Env", "MY_FLAG=-v"});
  CHECK_EQ(build.result.exitCode, 0);
  CHECK_EQ(build.log, "args= action= flag=-v setting=hello\n");
}

TEST("clean runs the legacy tool with the action clean") {
  const Run clean = run({"-target", "Make", "clean"});
  CHECK_EQ(clean.result.exitCode, 0);
  CHECK_CONTAINS(clean.result.out, "** CLEAN SUCCEEDED **");
  CHECK_EQ(clean.log, "args=clean a b action=clean flag= setting=unset\n");
}

TEST("install and installhdrs run the legacy tool with their action") {
  CHECK_EQ(run({"-target", "Make", "install"}).result.exitCode, 0);
  // The log has both runs.
  const Run headers = run({"-target", "Make", "installhdrs"});
  CHECK_EQ(headers.result.exitCode, 0);
  CHECK_EQ(headers.log,
           "args=install a b action=install flag= setting=unset\n"
           "args=installhdrs a b action=installhdrs flag= setting=unset\n");
}

TEST("a target that depends on a legacy target is built after it") {
  const Run build = run({"-target", "Tool"});
  CHECK_EQ(build.result.exitCode, 0);
  CHECK_EQ(build.log, "args=a b action= flag= setting=unset\n");
  CHECK(build.result.out.find("ExternalBuildToolExecution") <
        build.result.out.find("CompileC"));
}

TEST("a legacy tool that cannot be run fails the build") {
  const Run missing = run({"-target", "Missing"});
  CHECK_EQ(missing.result.exitCode, 65);
  CHECK_CONTAINS(missing.result.out, "error: cannot run /nonexistent/tool");
}
