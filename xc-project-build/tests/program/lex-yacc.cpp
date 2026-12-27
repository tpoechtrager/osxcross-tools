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


// Sources of lex and yacc: the steps of Xcode 27.3, with the programs of
// the host.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Fake lex and yacc that write their outputs. 'yacc' is the name of the
// program for the grammars, 'lex' that of the scanners.
std::string makeTools(const std::string &bin, const std::string &yacc,
                      const std::string &lex) {
  REQUIRE(ut::writeFile(bin + "/" + yacc,
                        "#!/bin/sh\n"
                        "while [ \"$1\" != -b ]; do shift; done\n"
                        "echo code > \"$2.tab.c\"\n"
                        "echo header > \"$2.tab.h\"\n",
                        0755));
  REQUIRE(ut::writeFile(bin + "/" + lex,
                        "#!/bin/sh\n"
                        "while [ \"$1\" != -o ]; do shift; done\n"
                        "echo code > \"$2\"\n",
                        0755));
  return bin;
}

ut::RunResult build(const std::string &dir, const std::string &target,
                    const std::string &path,
                    const std::vector<std::string> &more = {}) {
  std::vector<std::string> args = {"-target", target,
                                   "CODE_SIGNING_ALLOWED=NO"};
  args.insert(args.end(), more.begin(), more.end());
  return harness::runProgram(args, dir, {"PATH=" + path});
}

} // unnamed namespace

TEST("yacc and lex run again with another SDKROOT") {
  const std::string dir = harness::copyProject("lexyacc");
  const std::string bin = harness::makeFakeToolchain();
  makeTools(bin, "yacc", "lex");
  REQUIRE(build(dir, "Parser", bin + ":/bin").exitCode == 0);

  // Their command lines do not name the SDK.
  const std::string sdk = ut::tmpDir() + "/sdks/MacOSX26.4.sdk";
  std::string settings;
  REQUIRE(ut::readFile(harness::fakeSDKPath("macosx") + "/SDKSettings.json",
                         settings));
  REQUIRE(ut::makeDirs(sdk));
  REQUIRE(ut::writeFile(sdk + "/SDKSettings.json", settings));

  const ut::RunResult result =
      build(dir, "Parser", bin + ":/bin", {"SDKROOT=" + sdk});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Yacc ");
  CHECK_CONTAINS(result.out, "Lex ");
}

TEST("yacc and lex run once before the sources are compiled") {
  const std::string dir = harness::copyProject("lexyacc");
  const std::string bin = harness::makeFakeToolchain();
  makeTools(bin, "yacc", "lex");
  const ut::RunResult r = build(dir, "Parser", bin + ":/bin");
  CHECK_EQ(r.exitCode, 0);
  const std::string derived =
      dir + "/build/lexyacc.build/Release/Parser.build/DerivedSources";

  CHECK_CONTAINS(r.out, "Yacc " + dir + "/gram.y (in target 'Parser'");
  CHECK_CONTAINS(r.out,
                 "yacc -v -d -b " + derived + "/y " + dir + "/gram.y");
  CHECK_CONTAINS(r.out, "lex -i -o " + derived + "/scan.yy.c " + dir +
                            "/scan.l");
  CHECK(r.out.find(" -v ", r.out.find("CompileC ")) == std::string::npos);

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "-c " + derived + "/y.tab.c -o ");
  CHECK_CONTAINS(log, "/y.tab.o\n");
  CHECK_CONTAINS(log, "-c " + derived + "/scan.yy.c -o ");

  // Nothing changed, so the tools do not run again.
  const ut::RunResult second = build(dir, "Parser", bin + ":/bin");
  CHECK(second.out.find("Yacc ") == std::string::npos);
}

TEST("the output of an Objective-C grammar is copied to y.tab.m") {
  const std::string dir = harness::copyProject("lexyacc");
  const std::string bin = harness::makeFakeToolchain();
  makeTools(bin, "yacc", "lex");
  const ut::RunResult r = build(dir, "ObjC", bin + ":/bin");
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "Rename ");
  CHECK_CONTAINS(r.out, "/DerivedSources/y.tab.c y.tab.m (in target");
  CHECK_CONTAINS(harness::readToolLog("clang"), "-x objective-c ");
  CHECK_CONTAINS(harness::readToolLog("clang"), "/DerivedSources/y.tab.m -o ");
}

TEST("bison and flex are used without yacc and lex") {
  const std::string dir = harness::copyProject("lexyacc");
  const std::string bin = harness::makeFakeToolchain();
  makeTools(bin, "bison", "flex");
  const ut::RunResult r = build(dir, "Parser", bin + ":/bin");
  CHECK_EQ(r.exitCode, 0);
}

TEST("a missing program for a grammar stops the build and names it") {
  const std::string dir = harness::copyProject("lexyacc");
  const std::string bin = harness::makeFakeToolchain();
  const ut::RunResult r =
      build(dir, "ObjC", bin + ":/bin", {"YACC=/nonexistent/yacc"});
  CHECK_EQ(r.exitCode, 65);
  CHECK_CONTAINS(r.out, "/nonexistent/yacc");
}

TEST("two grammars in one target are an error") {
  const std::string dir = harness::copyProject("lexyacc");
  const ut::RunResult r = build(dir, "Two", "/usr/bin:/bin");
  CHECK_EQ(r.exitCode, 65);
  CHECK_CONTAINS(r.out + r.err, "multiple commands produce");
}
