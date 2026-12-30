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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

// The commands that are not ours, the usage and the passing on.

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <sstream>

#include "common/base/platform/process.h"
#include "harness/run.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Runs diskutil in a child, which the tool 'tool' replaces.
int passOn(const std::vector<std::string> &args, const std::string &tool) {
  const pid_t child = fork();
  REQUIRE(child >= 0);

  if (child == 0) {
    std::ostringstream out, err;
    _exit(program::run(args, tool, out, err) + 100);
  }

  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  REQUIRE(WIFEXITED(status));
  return WEXITSTATUS(status);
}

} // unnamed namespace

TEST("commands that are not ours go to the system tool") {
  const std::string dir = ut::tmpDir();
  // It writes its arguments, one per line.
  REQUIRE(ut::writeFile(dir + "/tool", "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"" +
                                           dir + "/args\"\nexit 7\n"));
  REQUIRE(chmod((dir + "/tool").c_str(), 0755) == 0);

  for (const std::vector<std::string> &args :
       std::vector<std::vector<std::string> >{
           {"list", "-plist", "a b"},
           {"image", "attach", "--nobrowse", "x.dmg"},
           {"image", "--verbose", "resize", "--size", "1g", "x"},
           {"image", "--bogus", "chpass"}}) {
    REQUIRE(ut::writeFile(dir + "/args", ""));
    CHECK_EQ(passOn(args, dir + "/tool"), 7);
    std::string expected, found;

    for (const std::string &arg : args)
      expected += arg + "\n";

    REQUIRE(ut::readFile(dir + "/args", found));
    CHECK_EQ(found, expected);
  }

  // Ours, also when malformed, is not passed on.
  REQUIRE(ut::writeFile(dir + "/args", ""));
  CHECK_EQ(passOn({"image", "create", "from", "--bogus"}, dir + "/tool"), 164);
  CHECK_EQ(passOn({"image", "bogus"}, dir + "/tool"), 164);
  // The command decides, not an operand with the name of another.
  CHECK_EQ(passOn({"image", "--bogus", "create", "from", "src", "attach"},
                  dir + "/tool"),
           164);
  CHECK_EQ(passOn({"image", "--bogus", "info", "resize"}, dir + "/tool"), 164);
  CHECK_EQ(passOn({"image", "create", "blank", "--size", "1m", "--fs", "ExFAT",
                   "x"},
                  dir + "/tool"),
           101);
  std::string found;
  REQUIRE(ut::readFile(dir + "/args", found));
  CHECK_EQ(found, "");

  CHECK_EQ(passOn({"list"}, dir + "/none"), 101);

  // It does not run itself.
  if (!platform::getExecutablePath().empty())
    CHECK_EQ(passOn({"list"}, platform::getExecutablePath()), 101);
}

TEST("without a system tool other commands are refused") {
  const harness::Result result = harness::runTool({"list"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Error: 'list' is not supported; only 'image' is\n");
  CHECK_EQ(harness::runTool({"image", "attach", "x"}).status, 1);
  CHECK_EQ(harness::runTool({}).status, 1);
  CHECK_EQ(harness::runTool({"--help"}).status, 0);
  CHECK_EQ(harness::runTool({"image"}).status, 0);
  CHECK_EQ(harness::runTool({"image", "create", "from"}).status, 0);
  CHECK_CONTAINS(harness::runTool({"--version"}).out, "diskutil");
}
