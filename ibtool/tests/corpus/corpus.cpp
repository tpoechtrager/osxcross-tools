/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// tools/corpus.py with a small reference and substitutes for ibtool and
// nib-compare.

#include <cstdlib>

#include "common/base/util/file.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

void writeScript(const std::string &path, const std::string &text) {
  REQUIRE(ut::writeFile(path, "#!/bin/sh\n" + text));
  REQUIRE(util::setMode(path, 0755));
}

// Runs corpus.py on one document, for which Apple's ibtool exited with
// 'status' and ours and nib-compare do what 'ibtool' and 'compare' say.
ut::RunResult run(const std::string &status, const std::string &ibtool,
                  const std::string &compare,
                  const std::string &expected = std::string()) {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/corpus/x.xib", "x"));
  REQUIRE(ut::writeFile(dir + "/reference/list.tsv",
                        "1\tMacOSX.Cocoa\t./x.xib\n"));
  REQUIRE(ut::writeFile(dir + "/reference/pass1/1/status", status));
  REQUIRE(ut::writeFile(dir + "/reference/pass1/1/x.nib", "x"));
  writeScript(dir + "/ibtool", ibtool);
  writeScript(dir + "/compare", compare);
  std::vector<std::string> args = {
      harness::requirePython(),
      "-I",
      std::string(UT_SOURCE_DIR) + "/tests/tools/corpus.py",
      dir + "/corpus",
      dir + "/reference",
      "--list",
      "--ibtool",
      dir + "/ibtool",
      "--compare",
      dir + "/compare"};
  if (!expected.empty()) {
    REQUIRE(ut::writeFile(dir + "/expected", expected));
    args.push_back("--expect");
    args.push_back(dir + "/expected");
  }
  const char *path = std::getenv("PATH");
  return ut::runProcess(args, {std::string("PATH=") + (path ? path : "")});
}

// Writes the file that the arguments end with behind --compile.
const char *const Compiles = "while [ \"$1\" != --compile ]; do shift; done\n"
                             "echo x > \"$2\"\n";
const char *const Refuses = "echo 'x.xib: error: No.'; exit 1\n";

} // unnamed namespace

TEST("a comparison that fails in any way is a difference") {
  CHECK_EQ(run("0", Compiles, "exit 0\n", "1\n").exitCode, 0);
  for (const char *compare :
       {"exit 1\n", "kill -9 $$\n", "echo broken >&2\n",
        "echo 'tolerance order: 1'; exit 1\n"}) {
    ut::Context context(compare);
    const ut::RunResult result = run("0", Compiles, compare);
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.out, "1 different");
  }
}

TEST("documents that Apple refused, and expected ones") {
  ut::RunResult result = run("1", Refuses, "exit 0\n");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "apple-refused: 1 ./x.xib");
  result = run("1", Compiles, "exit 0\n");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "Apple refused this document");
  result = run("0", Refuses, "exit 0\n", "1\n");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "expected to be same: 1 is refused");
  result = run("0", Compiles, "exit 0\n", "2\n");
  CHECK_CONTAINS(result.out, "expected to be same: 2 is not in the reference");
}

TEST("repeated trait storages are a class of their own") {
  const ut::RunResult result = run(
      "0", Compiles, "echo 'tolerance storage copies: 2'\n", "1\n");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "1 same but for repeated trait storages");
  CHECK_CONTAINS(result.out, "0 same, 0 refused");
}
