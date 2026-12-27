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


// Build rules with a script: the steps of Xcode 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(const std::string &dir, const std::string &target,
                    const std::string &config = "") {
  const std::string bin = harness::makeFakeToolchain();
  std::vector<std::string> args = {"-target", target,
                                   "CODE_SIGNING_ALLOWED=NO"};

  if (!config.empty())
    args.insert(args.end(), {"-xcconfig", config});

  return harness::runProgram(args, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
}

std::string getDerived(const std::string &dir) {
  return dir + "/build/rules.build/Release/App.build/DerivedSources";
}

} // unnamed namespace

TEST("a script rule writes sources that are compiled and linked") {
  const std::string dir = harness::copyProject("rules");
  const ut::RunResult r = build(dir, "App");
  CHECK_EQ(r.exitCode, 0);
  const std::string derived = getDerived(dir);
  CHECK_CONTAINS(r.out, "RuleScriptExecution " + derived + "/one.c " + dir +
                            "/one.gen normal undefined_arch (in target 'App'");
  CHECK_CONTAINS(r.out, "RuleScriptExecution " + derived + "/x86_64/two.c " +
                            derived + "/x86_64/two.h " + dir +
                            "/two.tpl normal x86_64 (");
  CHECK_CONTAINS(r.out, "normal arm64 (in target 'App'");

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "-DFROM_RULE=1 ");
  CHECK_CONTAINS(log, "-c " + derived + "/one.c -o ");
  CHECK_CONTAINS(log, "-c " + derived + "/arm64/two.c -o ");
  CHECK(log.find("-DPER_FILE") == std::string::npos);

  // An object of a rule is linked as it is.
  std::string list;
  REQUIRE(ut::readFile(dir + "/build/rules.build/Release/App.build/"
                             "Objects-normal/arm64/App.LinkFileList",
                       list));
  CHECK_CONTAINS(list, derived + "/arm64/three.o\n");
  CHECK_CONTAINS(list, "/Objects-normal/arm64/one.o\n");
}

TEST("a rule does not run for the architectures that exclude its file") {
  const std::string dir = harness::copyProject("rules");
  REQUIRE(ut::writeFile(
      dir + "/arch.xcconfig",
      "EXCLUDED_SOURCE_FILE_NAMES[arch=x86_64] = two.tpl\n"));
  const ut::RunResult r = build(dir, "App", "arch.xcconfig");
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "/two.tpl normal arm64 (");
  CHECK_NOT_CONTAINS(r.out, "/two.tpl normal x86_64 (");
  CHECK_NOT_CONTAINS(harness::readToolLog("clang"), "/x86_64/two.c");
}

TEST("the script of a rule sees the file and its outputs") {
  const std::string dir = harness::copyProject("rules");
  CHECK_EQ(build(dir, "App").exitCode, 0);
  std::string env;
  REQUIRE(ut::readFile(getDerived(dir) + "/one.c.env", env));

  for (const char *line :
       {"CURRENT_ARCH=undefined_arch", "INPUT_FILE_BASE=one",
        "INPUT_FILE_NAME=one.gen", "INPUT_FILE_SUFFIX=.gen",
        "OTHER_INPUT_FILE_FLAGS=-DPER_FILE", "SCRIPT_INPUT_FILE_COUNT=1",
        "SCRIPT_OUTPUT_FILE_COUNT=1"})
    CHECK_CONTAINS(env, std::string(line) + "\n");

  CHECK_CONTAINS(env, "SCRIPT_INPUT_FILE_0=" + dir + "/extra.txt\n");
}

TEST("a rule runs for a resource once, and again if its input changes") {
  const std::string dir = harness::copyProject("rules");
  CHECK_EQ(build(dir, "App").exitCode, 0);
  std::string data;
  REQUIRE(ut::readFile(dir + "/build/Release/data.res.out", data));
  CHECK_EQ(data, "data\n");

  CHECK(build(dir, "App").out.find("RuleScriptExecution") ==
        std::string::npos);
  REQUIRE(ut::writeFile(dir + "/extra.txt", "other\n"));
  CHECK_CONTAINS(build(dir, "App").out, "/one.gen normal undefined_arch");
}

TEST("a script rule without outputs is an error") {
  const std::string dir = harness::copyProject("rules");
  const ut::RunResult r = build(dir, "NoOutputs");
  CHECK_EQ(r.exitCode, 65);
  CHECK_CONTAINS(r.out, "error: shell script build rule for '" + dir +
                            "/one.gen' must declare at least one output file "
                            "(in target 'NoOutputs'");
}
