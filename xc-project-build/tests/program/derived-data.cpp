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

// Where a build of a scheme writes: derived data, or the directories of a
// project that sets SYMROOT or OBJROOT. The expectations are those of Xcode
// 27.3.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A copy of the tool project with assignment in the Release settings of the
// target and, unless releaseOnly, in the Debug ones, which the scheme uses.
std::string makeProject(const std::string &assignment,
                        bool releaseOnly = false) {
  const std::string dir = harness::copyProject("tool");
  const std::string path = dir + "/tool.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(path, text));
  const std::string before = "PRODUCT_NAME = \"$(TARGET_NAME)\";";
  const size_t release = text.find(before);
  REQUIRE(release != std::string::npos);
  const size_t debug = text.find(before, release + 1);
  REQUIRE(debug != std::string::npos);

  if (!releaseOnly)
    text.insert(debug, assignment);

  text.insert(release, assignment);
  REQUIRE(ut::writeFile(path, text));
  return dir;
}

std::string showSettings(const std::string &dir,
                         const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  std::vector<std::string> all = {"-scheme", "tool", "-derivedDataPath",
                                  dir + "/dd", "-showBuildSettings"};
  all.insert(all.end(), args.begin(), args.end());
  const ut::RunResult result =
      harness::runProgram(all, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  return result.out;
}

std::string line(const std::string &name, const std::string &value) {
  return "    " + name + " = " + value + "\n";
}

} // unnamed namespace

TEST("a project that sets SYMROOT keeps its own directories") {
  const std::string dir = makeProject("SYMROOT = out; ");
  const std::string out = showSettings(dir, {});
  CHECK_CONTAINS(out, line("SYMROOT", dir + "/out"));
  CHECK_CONTAINS(out, line("OBJROOT", dir + "/out"));
}

TEST("a project that sets only OBJROOT keeps its own directories") {
  const std::string dir = makeProject("OBJROOT = obj; ");
  const std::string out = showSettings(dir, {});
  CHECK_CONTAINS(out, line("SYMROOT", dir + "/build"));
  CHECK_CONTAINS(out, line("OBJROOT", dir + "/obj"));
}

TEST("SYMROOT of another configuration ends the derived data layout") {
  const std::string dir = makeProject("SYMROOT = out; ", /*releaseOnly=*/true);
  CHECK_CONTAINS(showSettings(dir, {}), line("SYMROOT", dir + "/build"));
}

TEST("a conditional SYMROOT leaves the derived data layout") {
  const std::string dir = makeProject("\"SYMROOT[sdk=macosx*]\" = out; ");
  CHECK_CONTAINS(showSettings(dir, {}),
                 line("SYMROOT", dir + "/dd/Build/Products"));
}

TEST("SYMROOT on the command line leaves OBJROOT in derived data") {
  const std::string dir = makeProject("");
  const std::string out = showSettings(dir, {"SYMROOT=out"});
  CHECK_CONTAINS(out, line("SYMROOT", dir + "/out"));
  CHECK_CONTAINS(out,
                 line("OBJROOT", dir + "/dd/Build/Intermediates.noindex"));
}

TEST("a workspace and archive use derived data whatever the project sets") {
  const std::string dir = makeProject("SYMROOT = out; ");
  REQUIRE(ut::writeFile(
      dir + "/w.xcworkspace/contents.xcworkspacedata",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<Workspace version=\"1.0\">\n"
      "<FileRef location=\"group:tool.xcodeproj\"></FileRef>\n"
      "</Workspace>\n"));
  CHECK_CONTAINS(showSettings(dir, {"-workspace", "w.xcworkspace"}),
                 line("SYMROOT", dir + "/dd/Build/Products"));
  CHECK_CONTAINS(showSettings(dir, {"archive"}),
                 line("SYMROOT", dir + "/dd/Build/Intermediates.noindex/"
                                       "ArchiveIntermediates/tool/"
                                       "BuildProductsPath"));
}

TEST("an .xcconfig file that sets SYMROOT counts") {
  const std::string dir = harness::copyProject("xcconfig");
  std::string text;
  REQUIRE(ut::readFile(dir + "/project.xcconfig", text));
  REQUIRE(ut::writeFile(dir + "/project.xcconfig", text + "SYMROOT = out\n"));
  const std::string bin = harness::makeFakeSDKs();
  const ut::RunResult result = harness::runProgram(
      {"-scheme", "xcconfig", "-derivedDataPath", dir + "/dd",
       "-showBuildSettings"},
      dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_CONTAINS(result.out, line("SYMROOT", dir + "/out"));
}
