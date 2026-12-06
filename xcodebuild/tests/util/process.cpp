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


// Running other programs (src/util/process.h).

#include <string>

#include "framework/files.h"
#include "framework/test.h"
#include "util/process.h"

TEST("the output and exit code of a program") {
  const std::string script = ut::writeScript(
      "prog", "echo \"out $1\"; echo err >&2; exit 3");
  std::string output;
  int exitCode;
  REQUIRE(util::captureOutput({script, "a b"}, output, exitCode));
  CHECK_EQ(output, "out a b\n");
  CHECK_EQ(exitCode, 3);
}

TEST("programs are found in PATH") {
  ut::writeScript("found-in-path", "echo yes");
  ut::ScopedEnv path("PATH", ut::tmpDir().c_str());
  std::string output;
  int exitCode;
  REQUIRE(util::captureOutput({"found-in-path"}, output, exitCode));
  CHECK_EQ(output, "yes\n");
  CHECK_EQ(exitCode, 0);
}

TEST("a program that cannot be started") {
  std::string output = "x";
  int exitCode = 0;
  CHECK(!util::captureOutput({ut::tmpDir() + "/missing"}, output, exitCode));
  CHECK_EQ(output, "");
  CHECK_EQ(exitCode, -1);
  CHECK(!util::captureOutput({}, output, exitCode));
}

TEST("a program that ends by a signal") {
  const std::string script = ut::writeScript("killed", "kill -9 $$");
  std::string output;
  int exitCode = 0;
  REQUIRE(util::captureOutput({script}, output, exitCode));
  CHECK_EQ(exitCode, -1);
}
