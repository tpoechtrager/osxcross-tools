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

#include "test-framework/files.h"
#include "test-framework/test.h"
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

TEST("a started program writes both outputs into one") {
  const std::string script = ut::writeScript(
      "both", "echo \"out $1 $XB_VALUE\"; pwd; echo err >&2; exit 4");
  util::Process process;
  std::string error;
  REQUIRE(util::startProcess({script, "a"}, "/", {"XB_VALUE=v=1"}, process,
                             error));
  std::vector<util::Process *> running = {&process};
  CHECK_EQ(util::waitForAny(running), 0u);
  CHECK_EQ(process.output, "out a v=1\n/\nerr\n");
  CHECK_EQ(process.exitCode, 4);
  CHECK_EQ(process.outputFD, -1);
}

TEST("the first program that ends is reported first") {
  const std::string slow = ut::writeScript("slow", "sleep 1; echo slow");
  const std::string fast = ut::writeScript("fast", "echo fast");
  util::Process first;
  util::Process second;
  std::string error;
  REQUIRE(util::startProcess({slow}, "", {}, first, error));
  REQUIRE(util::startProcess({fast}, "", {}, second, error));
  std::vector<util::Process *> running = {&first, &second};
  REQUIRE(util::waitForAny(running) == 1);
  CHECK_EQ(second.output, "fast\n");
  CHECK_EQ(second.exitCode, 0);
  running.erase(running.begin() + 1);
  REQUIRE(util::waitForAny(running) == 0);
  CHECK_EQ(first.output, "slow\n");
}

TEST("PATH of the environment finds the program") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bin/only-here",
                        "#!/bin/sh\necho here\n", 0755));
  util::Process process;
  std::string error;
  REQUIRE(util::startProcess({"only-here"}, "",
                             {"PATH=" + ut::tmpDir() + "/bin:/usr/bin:/bin"},
                             process, error));
  std::vector<util::Process *> running = {&process};
  util::waitForAny(running);
  CHECK_EQ(process.output, "here\n");
}

TEST("a program or directory that does not exist") {
  util::Process process;
  std::string error;
  CHECK(!util::startProcess({ut::tmpDir() + "/missing"}, "", {}, process,
                            error));
  CHECK_CONTAINS(error, "cannot run " + ut::tmpDir() + "/missing: ");
  CHECK(!util::startProcess({"/bin/sh", "-c", "true"},
                            ut::tmpDir() + "/nowhere", {}, process, error));
  CHECK_CONTAINS(error, "cannot enter " + ut::tmpDir() + "/nowhere: ");
  CHECK(!util::startProcess({}, "", {}, process, error));
}
