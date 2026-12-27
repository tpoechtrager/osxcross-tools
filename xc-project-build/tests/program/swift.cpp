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


// The checks of targets with Swift sources before a build. The messages for
// SWIFT_VERSION are those of Xcode 27.3.

#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(const std::string &dir,
                    const std::vector<std::string> &args,
                    const std::vector<std::string> &env =
                        std::vector<std::string>()) {
  std::vector<std::string> environment = {
      "PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"};
  environment.insert(environment.end(), env.begin(), env.end());
  return harness::runProgram(args, dir, environment);
}

// A copy of the tool project whose source is main.swift.
std::string copySwiftProject() {
  const std::string dir = harness::copyProject("tool");
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  const std::string from = "lastKnownFileType = sourcecode.c.c;\n\t\t\t"
                           "path = main.c;";
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(),
               "lastKnownFileType = sourcecode.swift;\n\t\t\t"
               "path = main.swift;");
  REQUIRE(ut::writeFile(file, text));
  REQUIRE(ut::writeFile(dir + "/main.swift", "print(1)\n"));
  return dir;
}

const std::string Where = " (in target 'tool' from project 'tool')\n";

} // unnamed namespace

TEST("a Swift target without a Swift compiler") {
  const std::string dir = copySwiftProject();
  const std::vector<std::string> env = {"FAKE_NO_SWIFT=1"};
  const std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64",
                                         "SWIFT_VERSION=5.0"};
  const ut::RunResult result = build(dir, args, env);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: target 'tool' has Swift sources, but xcrun finds no "
                 "Swift compiler for SDK macosx26.5: xcrun: cannot find the "
                 "Swift toolchain\n");
  CHECK_CONTAINS(result.err, "** BUILD FAILED **");
  CHECK(!util::pathExists(dir + "/build"));

  // Only a build needs a compiler.
  for (const char *action : {"clean", "-dry-run", "-showBuildSettings"}) {
    ut::Context context(action);
    std::vector<std::string> other = args;
    other.push_back(action);
    const ut::RunResult run = build(dir, other, env);
    CHECK_EQ(run.exitCode, 0);
    CHECK_NOT_CONTAINS(run.out, "Swift compiler");
  }
}

TEST("a Swift target asks for the compiler of each architecture") {
  const std::string dir = copySwiftProject();
  CHECK_EQ(build(dir, {"-alltargets", "SWIFT_VERSION=5.0"}).exitCode, 0);
  const std::string log = harness::readToolLog("swiftc");
  CHECK_CONTAINS(log, "-target arm64-apple-macos11.0 ");
  CHECK_CONTAINS(log, "-target x86_64-apple-macos11.0 ");
}

TEST("the settings of a Swift target") {
  const std::string dir = copySwiftProject();
  struct Case {
    const char *setting;
    const char *error;
  };

  for (const Case &row :
       {Case{"SWIFT_VERSION=",
             "SWIFT_VERSION '' is unsupported, supported versions are: 4.0, "
             "4.2, 5.0, 6.0."},
        Case{"ENABLE_ADDRESS_SANITIZER=YES",
             "ENABLE_ADDRESS_SANITIZER is 'YES', which xc-project-build does "
             "not support for Swift"}}) {
    ut::Context context(row.setting);
    std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};

    if (std::string(row.setting) != "SWIFT_VERSION=")
      args.push_back("SWIFT_VERSION=5");

    args.push_back(row.setting);
    const ut::RunResult result = build(dir, args);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out, "error: " + std::string(row.error) + Where);
    CHECK_CONTAINS(result.err, "** BUILD FAILED **");
  }

  // Nothing was compiled.
  CHECK_NOT_CONTAINS(harness::readToolLog("swiftc"), "-emit-module");

  // A target without Swift sources needs neither.
  REQUIRE(util::removeTree(harness::toolLog()));
  const ut::RunResult c = build(harness::copyProject("app"),
                                {"-alltargets", "ARCHS=x86_64"},
                                {"FAKE_NO_SWIFT=1"});
  CHECK_EQ(c.exitCode, 0);
  CHECK_EQ(harness::readToolLog("swiftc"), "");
}

TEST("a Swift source with a line break in its path") {
  const std::string dir = copySwiftProject();
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find("path = main.swift;") != std::string::npos);
  text.replace(text.find("path = main.swift;"), 18,
               "path = \"main\\n.swift\";");
  REQUIRE(ut::writeFile(file, text));
  REQUIRE(ut::writeFile(dir + "/main\n.swift", "print(1)\n"));
  const ut::RunResult result =
      build(dir, {"-alltargets", "ARCHS=x86_64", "SWIFT_VERSION=5"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, ".swift' has a line break" + Where);
  CHECK_NOT_CONTAINS(harness::readToolLog("swiftc"), "-emit-module");
}

TEST("the Swift settings of one architecture") {
  const std::string dir = copySwiftProject();
  const std::vector<std::string> args = {
      "-alltargets", "ARCHS=arm64 x86_64", "ONLY_ACTIVE_ARCH=NO",
      "SWIFT_VERSION=5", "-xcconfig", "arch.xcconfig"};
  REQUIRE(ut::writeFile(dir + "/arch.xcconfig",
                        "SWIFT_LTO[arch=arm64] = YES\n"));
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: SWIFT_LTO is 'YES', which "
                             "xc-project-build does not support for Swift" +
                                 Where);

  // An architecture without Swift sources needs neither a compiler nor valid
  // settings.
  REQUIRE(ut::writeFile(
      dir + "/arch.xcconfig",
      "SWIFT_LTO[arch=x86_64] = YES\n"
      "SWIFT_EXEC[arch=x86_64] = /no/swiftc\n"
      "EXCLUDED_SOURCE_FILE_NAMES[arch=x86_64] = main.swift\n"
      "VERSIONING_SYSTEM = apple-generic\n"
      "CURRENT_PROJECT_VERSION = 1\n"));
  result = build(dir, args);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}

TEST("Swift sources cannot be built for Mac Catalyst") {
  const std::string dir = copySwiftProject();
  const ut::RunResult result =
      build(dir, {"-alltargets", "ARCHS=x86_64", "SWIFT_VERSION=5",
                  "SUPPORTS_MACCATALYST=YES", "SDK_VARIANT=iosmac"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: Swift sources cannot be built for Mac Catalyst yet" +
                     Where);
  // Nothing was compiled.
  CHECK_NOT_CONTAINS(harness::readToolLog("swiftc"), "-emit-module");
}

TEST("a deployment target that the Swift compiler cannot build for") {
  const std::string dir = copySwiftProject();
  const std::string resources = harness::makeFakeToolchain() + "/../swift";
  const std::vector<std::string> args = {
      "-alltargets", "ARCHS=arm64 x86_64", "ONLY_ACTIVE_ARCH=NO",
      "SWIFT_VERSION=5", "MACOSX_DEPLOYMENT_TARGET=10.13"};
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: MACOSX_DEPLOYMENT_TARGET is 10.13, but the Swift "
                 "compiler builds for x86_64 only from 10.14.4" +
                     Where);
  CHECK_CONTAINS(result.err, "** BUILD FAILED **");
  CHECK_NOT_CONTAINS(harness::readToolLog("swiftc"), "-emit-module");

  // macOS has had Swift on arm64 from the start.
  result = build(dir, {"-alltargets", "ARCHS=arm64", "SWIFT_VERSION=5",
                       "MACOSX_DEPLOYMENT_TARGET=10.13"});
  CHECK_EQ(result.exitCode, 0);

  // A compiler with the layouts of the old system can.
  REQUIRE(util::makeDirectories(resources + "/macosx"));
  REQUIRE(ut::writeFile(resources + "/macosx/layouts-x86_64.yaml", ""));
  result = build(dir, args);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}
