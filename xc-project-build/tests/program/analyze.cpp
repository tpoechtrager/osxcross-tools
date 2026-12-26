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


// The action analyze and RUN_CLANG_STATIC_ANALYZER: the steps of Xcode
// 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult run(const std::vector<std::string> &args,
                  const std::string &dir) {
  const std::string bin = harness::makeFakeToolchain();
  return harness::runProgram(args, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("analyze builds and analyzes each source with all checks") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r =
      run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO", "analyze"}, dir);
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "Analyze " + dir + "/main.c normal arm64 (in target");
  CHECK_CONTAINS(r.out, "CompileC ");
  CHECK_CONTAINS(r.out, "** ANALYZE SUCCEEDED **");

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "-D__clang_analyzer__ -Xclang "
                      "-analyzer-output=plist-multi-file ");
  CHECK_CONTAINS(log, "--analyze " + dir + "/main.c -o " + dir +
                          "/build/tool.build/Release/tool.build/"
                          "StaticAnalyzer/tool/tool/normal/arm64/main.plist");
  CHECK(log.find("mode=shallow") == std::string::npos);
}

TEST("RUN_CLANG_STATIC_ANALYZER analyzes in a build, without deep checks") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r = run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO",
                               "RUN_CLANG_STATIC_ANALYZER=YES"},
                              dir);
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "AnalyzeShallow " + dir + "/main.c normal x86_64");
  CHECK_CONTAINS(r.out, "** BUILD SUCCEEDED **");
  CHECK_CONTAINS(harness::readToolLog("clang"), "-Xclang mode=shallow ");
}

TEST("a build does not analyze") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r =
      run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO"}, dir);
  CHECK_EQ(r.exitCode, 0);
  CHECK(r.out.find("Analyze") == std::string::npos);
}
