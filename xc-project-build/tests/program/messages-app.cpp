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

// An iMessage app with its extension (tests/projects/messages-app). The SDKs,
// the compiler, the program of Apple's and actool are fakes.

#include <string>
#include <vector>

#include <pwd.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// An actool that appends its arguments to a file.
std::string writeActool() {
  const std::string path = ut::tmpDir() + "/actool";
  REQUIRE(ut::writeFile(
      path,
      "#!/bin/sh\n"
      "echo \"$*\" >> \"$0.log\"\n"
      "case $* in *--version*) echo 'short-bundle-version 99'; exit 0 ;; esac\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  --compile) mkdir -p \"$2\" && echo car > \"$2/Assets.car\" ;;\n"
      "  --output-partial-info-plist) echo '<plist version=\"1.0\"><dict/>"
      "</plist>' > \"$2\" ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n",
      0755));
  return path;
}

ut::RunResult runIn(const std::string &dir, const std::string &action,
                    const std::vector<std::string> &more = {}) {
  const std::string bin = harness::makeFakeToolchain();
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  std::vector<std::string> args = {
      "-scheme", "Ext", "-destination", "generic/platform=iOS",
      "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath",
      ut::tmpDir() + "/A.xcarchive", "CODE_SIGNING_ALLOWED=NO", action};
  args.insert(args.end(), more.begin(), more.end());
  return harness::runProgram(args, dir,
                             {"PATH=" + bin + ":/usr/bin:/bin",
                              std::string("USER=") + user->pw_name,
                              "ACTOOL=" + writeActool()});
}

// A copy of another name, which the archive does not keep.
void writeStub(const std::string &dir) {
  REQUIRE(ut::writeFile(dir + "/Stub",
                        util::toString(harness::readMachO("arm64-ios")),
                        0755));
}

} // unnamed namespace

TEST("an archive of an iMessage app") {
  const std::string dir = harness::copyProject("messages-app");
  writeStub(dir);
  const ut::RunResult result = runIn(dir, "archive");

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const std::string app = archive + "/Products/Applications/Msg.app";
  const std::string program =
      util::toString(harness::readMachO("arm64-ios"));
  std::string data;
  REQUIRE(ut::readFile(app + "/Msg", data));
  CHECK(data == program);
  REQUIRE(ut::readFile(archive + "/MessagesApplicationSupport/"
                                 "MessagesApplicationStub",
                       data));
  CHECK(data == program);
  CHECK(ut::pathExists(app + "/PlugIns/Ext.appex/Ext"));
  REQUIRE(ut::readFile(app + "/Info.plist", data));
  CHECK_CONTAINS(data, "LSApplicationLaunchProhibited");

  REQUIRE(ut::readFile(ut::tmpDir() + "/actool.log", data));
  CHECK_CONTAINS(data, " --stickers-icon-role host-app ");
  CHECK_CONTAINS(data, " --include-sticker-content --stickers-icon-role "
                       "extension ");
  CHECK_NOT_CONTAINS(data, "--standalone-icon-behavior");
}

TEST("an iMessage app without the program of Apple's") {
  const std::string dir = harness::copyProject("messages-app");
  const ut::RunResult result = runIn(dir, "build");
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "Stub' for the product does not exist. "
                 "MESSAGES_APPLICATION_PRODUCT_BINARY_SOURCE_PATH names it");
}

TEST("sticker packs are not built") {
  const std::string dir = harness::copyProject("messages-app");
  writeStub(dir);
  const std::string file = dir + "/messages-app.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const std::string type = ".app-extension.messages\"";
  REQUIRE(project.find(type) != std::string::npos);
  project.replace(project.find(type), type.size(),
                  ".app-extension.messages-sticker-pack\"");
  REQUIRE(ut::writeFile(file, project));
  const ut::RunResult result = runIn(dir, "build");
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "the product type 'com.apple.product-type.app-extension."
                 "messages-sticker-pack' is not supported");
}

TEST("an iMessage app gets no scheme of its own") {
  const std::string dir = harness::copyProject("messages-app");
  const std::string bin = harness::makeFakeToolchain();
  const ut::RunResult result = harness::runProgram(
      {"-list"}, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Schemes:\n        Ext\n\n");
}
