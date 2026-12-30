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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// Running other programs (base/platform/process.h).

#include <cstdlib>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/process.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("the output and exit code of a program") {
  const std::string script =
      ut::writeScript("prog", "echo \"out $1\"; echo err >&2; exit 3");
  std::string output;
  int exitCode;
  REQUIRE(platform::captureOutput({script, "a b"}, output, exitCode));
  CHECK_EQ(output, "out a b\n");
  CHECK_EQ(exitCode, 3);
}

TEST("programs are found in PATH") {
  ut::writeScript("found-in-path", "echo yes");
  ut::ScopedEnv path("PATH", ut::tmpDir().c_str());
  std::string output;
  int exitCode;
  REQUIRE(platform::captureOutput({"found-in-path"}, output, exitCode));
  CHECK_EQ(output, "yes\n");
  CHECK_EQ(exitCode, 0);
}

TEST("a program that cannot be started") {
  std::string output = "x";
  int exitCode = 0;
  CHECK(
      !platform::captureOutput({ut::tmpDir() + "/missing"}, output, exitCode));
  CHECK_EQ(output, "");
  CHECK_EQ(exitCode, -1);
  CHECK(!platform::captureOutput({}, output, exitCode));
}

TEST("a program that ends by a signal") {
  const std::string script = ut::writeScript("killed", "kill -9 $$");
  std::string output;
  int exitCode = 0;
  REQUIRE(platform::captureOutput({script}, output, exitCode));
  CHECK_EQ(exitCode, -1);
}

TEST("a started program writes both outputs into one") {
  const std::string script = ut::writeScript(
      "both", "echo \"out $1 $XB_VALUE\"; pwd; echo err >&2; exit 4");
  platform::Process process;
  std::string error;
  REQUIRE(platform::startProcess({script, "a"}, "/", {"XB_VALUE=v=1"}, process,
                                 error));
  std::vector<platform::Process *> running = {&process};
  CHECK_EQ(platform::waitForAny(running), 0u);
  CHECK_EQ(process.output, "out a v=1\n/\nerr\n");
  CHECK_EQ(process.exitCode, 4);
  CHECK_EQ(process.outputFD, -1);
}

TEST("an entry without '=' removes a variable of the environment") {
  const std::string script =
      ut::writeScript("removed", "echo \"${XB_VALUE-unset}\"");
  REQUIRE(!setenv("XB_VALUE", "set", 1));
  platform::Process process;
  std::string error;
  REQUIRE(platform::startProcess({script}, "", {"XB_VALUE"}, process, error));
  std::vector<platform::Process *> running = {&process};
  CHECK_EQ(platform::waitForAny(running), 0u);
  CHECK_EQ(process.output, "unset\n");
  REQUIRE(!unsetenv("XB_VALUE"));
}

TEST("the first program that ends is reported first") {
  // The slow program ends only after the test wrote to the FIFO, so that
  // the order does not depend on timing.
  const std::string fifo = ut::tmpDir() + "/slow-fifo";
  REQUIRE(mkfifo(fifo.c_str(), 0600) == 0);
  const std::string slow =
      ut::writeScript("slow", "read line < \"$1\"; echo slow");
  const std::string fast = ut::writeScript("fast", "echo fast");
  platform::Process first;
  platform::Process second;
  std::string error;
  REQUIRE(platform::startProcess({slow, fifo}, "", {}, first, error));
  REQUIRE(platform::startProcess({fast}, "", {}, second, error));
  std::vector<platform::Process *> running = {&first, &second};
  REQUIRE(platform::waitForAny(running) == 1);
  CHECK_EQ(second.output, "fast\n");
  CHECK_EQ(second.exitCode, 0);
  running.erase(running.begin() + 1);

  // Opening for writing waits until the program has opened the FIFO.
  const int fd = open(fifo.c_str(), O_WRONLY);
  REQUIRE(fd >= 0);
  CHECK_EQ(write(fd, "go\n", 3), 3);
  close(fd);
  REQUIRE(platform::waitForAny(running) == 0);
  CHECK_EQ(first.output, "slow\n");
}

TEST("PATH of the environment finds the program") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bin/only-here",
                        "#!/bin/sh\necho here\n", 0755));
  platform::Process process;
  std::string error;
  REQUIRE(platform::startProcess(
      {"only-here"}, "", {"PATH=" + ut::tmpDir() + "/bin:/usr/bin:/bin"},
      process, error));
  std::vector<platform::Process *> running = {&process};
  platform::waitForAny(running);
  CHECK_EQ(process.output, "here\n");
}

TEST("a program or directory that does not exist") {
  platform::Process process;
  std::string error;
  CHECK(!platform::startProcess({ut::tmpDir() + "/missing"}, "", {}, process,
                                error));
  CHECK_CONTAINS(error, "cannot run " + ut::tmpDir() + "/missing: ");
  CHECK(!platform::startProcess({"/bin/sh", "-c", "true"},
                                ut::tmpDir() + "/nowhere", {}, process, error));
  CHECK_CONTAINS(error, "cannot enter " + ut::tmpDir() + "/nowhere: ");
  CHECK(!platform::startProcess({}, "", {}, process, error));
}

TEST("the process is replaced only if the program can be run") {
  std::string error;
  platform::replaceProcess("/nowhere/program", {"program"}, error);
  CHECK_CONTAINS(error, "/nowhere/program: ");
}
