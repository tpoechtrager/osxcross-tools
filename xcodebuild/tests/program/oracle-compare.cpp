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


// tests/scripts/oracle-compare.py with a small oracle of its own: the tool
// project, its -list output as Apple's xcodebuild writes it, and the
// -showBuildSettings output of this xcodebuild with the paths of a Mac put
// in, as if Apple's xcodebuild had written it.

#include <string>

#include "framework/files.h"
#include "framework/test.h"
#include "harness/program.h"
#include "harness/python.h"
#include "harness/sdk.h"

namespace {

const char *const MacProject = "/Users/tester/oc-xcodebuild.noindex/"
                               "projects/tool";
const char *const MacSDK = "/Applications/Xcode.app/Contents/Developer/"
                           "Platforms/MacOSX.platform/Developer/SDKs/"
                           "MacOSX26.5.sdk";

void replaceAll(std::string &text, const std::string &from,
                const std::string &to) {
  if (from.empty())
    return;

  for (size_t pos = text.find(from); pos != std::string::npos;
       pos = text.find(from, pos + to.size()))
    text.replace(pos, from.size(), to);
}

// The oracle in tmpDir()/oracle. In the settings, 'from' is replaced by
// 'to' after the paths.
std::string makeOracle(const std::string &bin, const std::string &from,
                       const std::string &to) {
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);

  const std::string invocation =
      "Command line invocation:\n    /Applications/Xcode.app/Contents/"
      "Developer/usr/bin/xcodebuild";
  REQUIRE(ut::writeFile(
      oracle + "/apple/tool/list.txt",
      invocation + " -project tool.xcodeproj -list\n\n"
                   "Information about project \"tool\":\n"
                   "    Targets:\n        tool\n\n"
                   "    Build Configurations:\n        Debug\n        "
                   "Release\n\n"
                   "    If no build configuration is specified and -scheme "
                   "is not passed then \"Release\" is used.\n\n"
                   "    Schemes:\n        tool\n\n"));

  const ut::RunResult result = harness::runXcodebuild(
      {"-project", "tool.xcodeproj", "-target", "tool", "-configuration",
       "Debug", "-showBuildSettings"},
      oracle + "/projects/tool", {"PATH=" + bin + ":/usr/bin:/bin"});
  REQUIRE(result.exitCode == 0);

  std::string settings = result.out;
  replaceAll(settings, harness::xcodebuildPath(),
             "/Applications/Xcode.app/Contents/Developer/usr/bin/"
             "xcodebuild");
  replaceAll(settings, oracle + "/projects/tool", MacProject);
  replaceAll(settings, harness::fakeSDKPath("macosx"), MacSDK);
  replaceAll(settings, ut::tmpDir(), "/Users/tester");
  replaceAll(settings, "= tester", "= tester");
  replaceAll(settings, from, to);
  settings.insert(settings.find("    DSTROOT"),
                  "    DEVELOPER_DIR = /Applications/Xcode.app/Contents/"
                  "Developer\n");
  REQUIRE(ut::writeFile(oracle + "/apple/tool/settings/tool.Debug.txt",
                        settings));
  return oracle;
}

// Compares with the oracle; with 'haveSDK' false, xcrun finds no SDK for
// this xcodebuild.
ut::RunResult compare(const std::string &from, const std::string &to,
                      bool haveSDK = true) {
  const std::string bin = harness::makeFakeSDKs();
  const std::string oracle = makeOracle(bin, from, to);
  return ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::xcodebuildPath(), "tool"},
      {std::string("PATH=") + (haveSDK ? bin + ":" : "") + "/usr/bin:/bin",
       "HOME=" + ut::tmpDir(), "USER=tester"});
}

} // unnamed namespace

TEST("output that matches the oracle") {
  const ut::RunResult result = compare("", "");
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "tool/list.txt: same\n");
  CHECK_CONTAINS(result.out, "tool/settings/tool.Debug.txt [tool]: ");
  CHECK_CONTAINS(result.out, " same, 0 different, 1 only Apple's, "
                             "0 only ours\n");
}

TEST("a setting with another value or only in our output") {
  ut::RunResult result =
      compare("GCC_OPTIMIZATION_LEVEL = 0", "GCC_OPTIMIZATION_LEVEL = s");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, " same, 1 different, 1 only Apple's, "
                             "0 only ours\n"
                             "    GCC_OPTIMIZATION_LEVEL:\n"
                             "      apple: s\n"
                             "      ours:  0\n");

  result = compare("    YACC", "    YACC");
  CHECK_EQ(result.exitCode, 0);

  result = compare("    VALID_ARCHS = arm64 arm64e i386 x86_64\n", "");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, " same, 0 different, 1 only Apple's, "
                             "1 only ours\n"
                             "    VALID_ARCHS: only ours: arm64 arm64e i386 "
                             "x86_64\n");
}

TEST("settings of an SDK that this host does not have are skipped") {
  // Apple's SDKROOT is a path and ours is the name "macosx", as for the
  // iPhoneOS SDK of the Mac on a host with only a macOS SDK.
  const ut::RunResult result = compare("", "", /*haveSDK=*/false);
  CHECK_CONTAINS(result.out, " skipped (SDK not installed)\n");
  CHECK(result.out.find("    SDKROOT:\n") == std::string::npos);
  CHECK(result.out.find("LLVM_TARGET_TRIPLE_OS_VERSION:\n") ==
        std::string::npos);
  CHECK(result.out.find("MACOSX_DEPLOYMENT_TARGET:\n") == std::string::npos);
}

namespace {

// A case of apple/_cli as measure-cli-mac.sh writes it.
void writeCLICase(const std::string &oracle, const std::string &name,
                  const std::string &command, int code,
                  const std::string &out, const std::string &err) {
  const std::string base = oracle + "/apple/_cli/" + name;
  REQUIRE(ut::writeFile(base + ".cmd", command + "\n"));
  REQUIRE(ut::writeFile(base + ".rc", std::to_string(code) + "\n"));
  REQUIRE(ut::writeFile(base + ".out", out));
  REQUIRE(ut::writeFile(base + ".err", err));
}

ut::RunResult compareCLI(const std::string &oracle, const std::string &name) {
  return ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::xcodebuildPath(), "_cli/" + name},
      {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir(), "USER=tester"});
}

} // unnamed namespace

TEST("a command line case of the oracle") {
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  const std::string stamp =
      "2026-12-06 14:17:09.792 xcodebuild[28246:185268] Writing error "
      "result bundle to /var/folders/lf/T/ResultBundle.xcresult\n";
  const std::string message =
      "xcodebuild: error: The project 'tool.xcodeproj' does not contain a "
      "target named 'nope'.\n";
  const std::string out =
      "Command line invocation:\n    /Users/tester/oc-xcodebuild.noindex/"
      "Xcode.app/Contents/Developer/usr/bin/xcodebuild -project "
      "tool.xcodeproj -target nope\n\n";
  const std::string command =
      "cd tool; xcodebuild -project tool.xcodeproj -target nope";
  writeCLICase(oracle, "target-nope", command, 65, out, stamp + message);

  ut::RunResult result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "_cli/target-nope: same\n");

  writeCLICase(oracle, "target-nope", command, 66, out, stamp + message);
  result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "_cli/target-nope: different\n"
                             "    exit code: apple 66, ours 65\n");

  writeCLICase(oracle, "target-nope", command, 65, "",
               stamp + "xcodebuild: error: other\n");
  result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "    messages:\n"
                             "      apple: ['xcodebuild: error: other']\n");
  CHECK_CONTAINS(result.out, "    stdout:\n");
}
