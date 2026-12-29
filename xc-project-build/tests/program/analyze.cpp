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

#include "common/base/util/file.h"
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

TEST("the CLANG_ANALYZER settings change the checkers") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r = run(
      {"-target", "tool", "CODE_SIGNING_ALLOWED=NO", "analyze",
       "CLANG_ANALYZER_DEADCODE_DEADSTORES=NO", "CLANG_ANALYZER_NONNULL=NO",
       "CLANG_ANALYZER_DIVIDE_BY_ZERO=NO",
       "CLANG_ANALYZER_NULL_DEREFERENCE=NO",
       "CLANG_ANALYZER_SECURITY_INSECUREAPI_RAND=YES",
       "CLANG_ANALYZER_OTHER_CHECKERS=alpha.One",
       "CLANG_ANALYZER_OTHER_FLAGS=-DOTHER", "CLANG_ANALYZER_OUTPUT=html",
       "CLANG_ANALYZER_OUTPUT_DIR=results"},
      dir);
  CHECK_EQ(r.exitCode, 0);

  const std::string log = harness::readToolLog("clang");

  for (const char *part :
       {"-Xclang -analyzer-output=html ",
        "-analyzer-disable-checker -Xclang deadcode.DeadStores ",
        "-analyzer-disable-checker -Xclang nullability ",
        "silence-checkers=core.NullDereference;core.DivideZero",
        "-analyzer-checker -Xclang security.insecureAPI.rand ",
        "-analyzer-checker -Xclang alpha.One -Xclang -DOTHER "}) {
    ut::Context context(part);
    CHECK_CONTAINS(log, part);
  }

  CHECK_NOT_CONTAINS(log, "NoDiagnoseCallsToSystemHeaders");
  CHECK_NOT_CONTAINS(log, "SelfInit");
  CHECK_CONTAINS(log, "-o " + dir +
                          "/results/StaticAnalyzer/tool/tool/normal/arm64/"
                          "main.plist");
}

TEST("the arguments of the analyzer settings are in Xcode's order") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r =
      run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO", "analyze",
           "CLANG_ANALYZER_SECURITY_BUFFER_OVERFLOW_EXPERIMENTAL=YES",
           "CLANG_ANALYZER_MIG_CONVENTIONS=NO", "CLANG_ANALYZER_GCD=NO",
           "CLANG_ANALYZER_OTHER_FLAGS=-DA -DB",
           "CLANG_ANALYZER_DIVIDE_BY_ZERO=NO",
           "CLANG_ANALYZER_MALLOC=NO",
           "CLANG_ANALYZER_MEMORY_MANAGEMENT=YES",
           "CLANG_ANALYZER_DEFINES=-DONE -DTWO"},
          dir);
  CHECK_EQ(r.exitCode, 0);

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "-DONE -DTWO -Xclang -analyzer-output=");
  CHECK_CONTAINS(log, "-Xclang osx.API -Xclang -analyzer-config -Xclang "
                      "silence-checkers=.;core.DivideZero ");
  CHECK_CONTAINS(log, "security.ArrayBound -Xclang -DA -Xclang -DB ");
  CHECK(log.find("osx.API") < log.find("osx.MIG"));
  CHECK_NOT_CONTAINS(log, "unix.Malloc");
  CHECK_NOT_CONTAINS(log, "__clang_analyzer__");
}

TEST("CLANG_ANALYZER_EXEC names the program of the analyzer") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult r =
      run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO", "analyze",
           "CLANG_ANALYZER_EXEC=/nonexistent/analyzer"},
          dir);
  CHECK_EQ(r.exitCode, 65);
  CHECK_CONTAINS(r.out, "/nonexistent/analyzer");
}

TEST("the analyzer mode of the analyze action") {
  const struct {
    const char *setting;
    const char *kind;
  } cases[] = {
      {"CLANG_STATIC_ANALYZER_MODE_ON_ANALYZE_ACTION=shallow",
       "AnalyzeShallow "},
      {"CLANG_STATIC_ANALYZER_MODE=shallow", "AnalyzeShallow "},
  };

  for (const auto &row : cases) {
    ut::Context context(row.setting);
    const std::string dir = harness::copyProject("tool");
    const ut::RunResult r = run({"-target", "tool", "CODE_SIGNING_ALLOWED=NO",
                                 "analyze", row.setting},
                                dir);
    CHECK_EQ(r.exitCode, 0);
    CHECK_CONTAINS(r.out, row.kind);
    REQUIRE(util::removeTree(dir));
  }

  // The setting of the project is the one of a build.
  const std::string dir = harness::copyProject("tool");
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const size_t settings = project.find("buildSettings = {");
  REQUIRE(settings != std::string::npos);
  project.insert(settings + 17, " CLANG_STATIC_ANALYZER_MODE = shallow; ");
  REQUIRE(ut::writeFile(file, project));
  const ut::RunResult r = run(
      {"-target", "tool", "CODE_SIGNING_ALLOWED=NO", "analyze"}, dir);
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "Analyze " + dir);
}
