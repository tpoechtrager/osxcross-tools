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


// -compileCommands (extension): the format is that of Clang's JSON
// compilation database.

#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

json::Value readDatabase(const std::string &path) {
  std::string text;
  json::Value root;
  REQUIRE(ut::readFile(path, text));
  REQUIRE(json::parse(text, root) && root.isArray());
  return root;
}

std::string getArguments(const json::Value &entry) {
  std::string out;

  for (const json::Value &argument : entry["arguments"].values)
    out += argument.string + " ";

  return out;
}

} // unnamed namespace

TEST("compile commands: -dry-run writes them and the files they name") {
  const std::string dir = harness::copyProject("cxx-tool");
  const std::string bin = harness::makeFakeToolchain();
  const ut::RunResult result = harness::runProgram(
      {"-project", "cxx-tool.xcodeproj", "-dry-run", "-compileCommands",
       "out/compile_commands.json", "ARCHS=arm64 x86_64",
       "ONLY_ACTIVE_ARCH=NO"},
      dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::readToolLog("clang"), "");

  const json::Value database = readDatabase(dir + "/out/compile_commands.json");
  REQUIRE(database.size() == 2u);

  for (int i = 0; i < 2; ++i) {
    const json::Value &entry = database[i];
    CHECK_EQ(entry["directory"].string, dir);
    CHECK_EQ(entry["file"].string, dir + "/main.cpp");
    CHECK_EQ(entry["arguments"][0].string, bin + "/clang");
    CHECK_CONTAINS(getArguments(entry), "-x c++ ");
    CHECK_CONTAINS(getArguments(entry), "-c " + dir + "/main.cpp -o " +
                                            entry["output"].string + " ");
  }

  CHECK_CONTAINS(getArguments(database[0]), "-target arm64-");
  CHECK_CONTAINS(getArguments(database[1]), "-target x86_64-");

  // The header maps of the command line exist.
  const std::string arguments = getArguments(database[0]);
  const size_t end = arguments.find("-generated-files.hmap");
  REQUIRE(end != std::string::npos);
  const size_t start = arguments.rfind(' ', end) + 1;
  std::string data;
  CHECK(ut::readFile(arguments.substr(start, end - start) +
                         "-generated-files.hmap",
                     data));
}

TEST("compile commands: a build writes them too") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-compileCommands", "db.json"}, dir,
      {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(readDatabase(dir + "/db.json").size() > 0u);
}
