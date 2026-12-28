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


// CC, CPLUSPLUS, LD, LDPLUSPLUS and LIBTOOL replace the tools that xcrun
// finds. Which setting a step uses was measured with Apple's xcodebuild
// 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult run(const std::string &project, const std::string &dir,
                  const std::vector<std::string> &args,
                  const std::string &path = std::string()) {
  std::vector<std::string> command = {"-project", project + ".xcodeproj"};
  command.insert(command.end(), args.begin(), args.end());
  return harness::runProgram(
      command, dir,
      {"PATH=" + harness::makeFakeToolchain() + path + ":/usr/bin:/bin"});
}

ut::RunResult dryRun(const std::string &project,
                     std::vector<std::string> args) {
  args.push_back("-dry-run");
  return run(project, harness::projectDir(project), args);
}

// A program that logs its name and runs the fake tool of the same job.
std::string writeProgram(const std::string &name, const std::string &tool) {
  const std::string path = ut::tmpDir() + "/programs/" + name;
  REQUIRE(ut::writeFile(path,
                        "#!/bin/sh\necho " + name + " >> '" + ut::tmpDir() +
                            "/programs.log'\nexec '" +
                            harness::makeFakeToolchain() + "/xcrun' " + tool +
                            " \"$@\"\n",
                        0755));
  return path;
}

int countRuns(const std::string &name) {
  std::string text;
  ut::readFile(ut::tmpDir() + "/programs.log", text);
  int count = 0;

  for (size_t at = 0; (at = text.find(name + "\n", at)) != std::string::npos;
       ++at)
    ++count;

  return count;
}

bool has(const ut::RunResult &result, const std::string &text) {
  return result.out.find(text) != std::string::npos;
}

} // unnamed namespace

TEST("programs: CC compiles C and, without CPLUSPLUS, C++") {
  const std::string cc = "CC=" + writeProgram("mycc", "clang");
  const std::string cxx =
      "CPLUSPLUS=" + writeProgram("mycxx", "clang++");
  const std::string ccPath = ut::tmpDir() + "/programs/mycc -x ";
  const std::string cxxPath = ut::tmpDir() + "/programs/mycxx -x ";

  ut::RunResult result = dryRun("cxx-tool", {cc});
  CHECK(has(result, ccPath + "c++"));
  // The link is that of LDPLUSPLUS.
  CHECK(has(result, "    xcrun clang++ "));

  result = dryRun("cxx-tool", {cc, cxx, "analyze"});
  CHECK(has(result, cxxPath + "c++"));
  CHECK(!has(result, ccPath));
  // The analyzer runs it too.
  const size_t analyze = result.out.find("Analyze ");
  REQUIRE(analyze != std::string::npos);
  CHECK_CONTAINS(result.out.substr(analyze, result.out.find("\n\n", analyze) -
                                                analyze),
                 cxxPath + "c++");

  result = dryRun("tool", {cxx});
  CHECK(has(result, "    xcrun clang -x c "));
  CHECK(!has(result, cxxPath));
}

TEST("programs: LD links C, LDPLUSPLUS links C++, CXX is not used") {
  const std::string ld = writeProgram("myld", "clang");

  CHECK(has(dryRun("tool", {"LD=" + ld}), "    " + ld + " "));
  CHECK(!has(dryRun("cxx-tool", {"LD=" + ld}), "    " + ld + " "));
  CHECK(has(dryRun("cxx-tool", {"LDPLUSPLUS=" + ld}), "    " + ld + " "));
  CHECK(!has(dryRun("tool", {"LDPLUSPLUS=" + ld}), "    " + ld + " "));
  CHECK(!has(dryRun("cxx-tool", {"CXX=" + ld}), "    " + ld + " "));
}

TEST("programs: LIBTOOL, an .xcconfig and a name that xcrun finds") {
  const std::string libtool = writeProgram("mylibtool", "libtool");
  CHECK(has(dryRun("static-lib", {"LIBTOOL=" + libtool}),
            "    " + libtool + " -static"));

  const std::string cc = writeProgram("mycc", "clang");
  const std::string config = ut::tmpDir() + "/cc.xcconfig";
  REQUIRE(ut::writeFile(config, "CC = " + cc + "\n"));
  CHECK(has(dryRun("tool", {"-xcconfig", config}), cc + " -x c "));

  CHECK(has(dryRun("tool", {"CC=clang-99"}), "    xcrun clang-99 -x c "));
}

TEST("programs: a program that is not there stops the build") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      run("tool", dir, {"CC=/nonexistent/clang", "LD=a b/c"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: CC is '/nonexistent/clang' (set on the "
                             "command line), which is not a program that can "
                             "run");
  CHECK_CONTAINS(result.out, "error: LD is 'a b/c'");
  CHECK_EQ(harness::readToolLog("clang"), "");

  const std::string config = ut::tmpDir() + "/bad.xcconfig";
  REQUIRE(ut::writeFile(config, "CC = /nonexistent/clang\n"));
  CHECK_CONTAINS(run("tool", dir, {"-xcconfig", config}).out,
                 "(set in " + config + ":1)");
}

TEST("programs: a change of the program builds again") {
  const std::string dir = harness::copyProject("tool");
  const std::string first = writeProgram("first", "clang");
  const std::string second = writeProgram("second", "clang");

  CHECK_EQ(run("tool", dir, {"CC=" + first}).exitCode, 0);
  const int before = countRuns("first");
  CHECK(before > 0);
  CHECK_EQ(run("tool", dir, {"CC=" + first}).exitCode, 0);
  CHECK_EQ(countRuns("first"), before);

  CHECK_EQ(run("tool", dir, {"CC=" + second}).exitCode, 0);
  CHECK_EQ(countRuns("second"), before);
}

TEST("programs: a linker that cannot write object files fails the step") {
  // As the compiler of a toolchain with ld64.lld.
  const std::string ld = ut::tmpDir() + "/programs/lld-clang";
  REQUIRE(ut::writeFile(ld,
                        "#!/bin/sh\ncase \"$*\" in *-Wl,-r*) echo \"ld64.lld: "
                        "warning: Option \\`-r' is not yet implemented.\" >&2;"
                        " exit 1;; esac\nexec '" +
                            harness::makeFakeToolchain() +
                            "/xcrun' clang \"$@\"\n",
                        0755));
  const std::string dir = harness::copyProject("object-file");
  const ut::RunResult result =
      run("object-file", dir, {"-target", "mylib", "LD=" + ld});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: the linker cannot write an object file (-r)");
}
