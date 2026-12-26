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

// Unit test bundles. The expected command lines and settings are those of
// Xcode 27.3 for tests/projects/unit-tests.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir("unit-tests"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

// A directory with a XCTest.framework, as it is named with
// FRAMEWORK_SEARCH_PATHS.
std::string makeFramework() {
  const std::string dir = ut::tmpDir() + "/xctest";
  REQUIRE(ut::writeFile(dir + "/XCTest.framework/XCTest", ""));
  return dir;
}

size_t findStep(const std::string &out, const std::string &step) {
  return out.find("\n" + step);
}

} // unnamed namespace

TEST("a test bundle without XCTest is an error before the build") {
  const ut::RunResult result = runIn({"-alltargets", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: a unit test bundle needs XCTest.framework, which is "
                 "not in the SDK; add the directory that has it to "
                 "FRAMEWORK_SEARCH_PATHS (in target 'LogicTests' from project "
                 "'unit-tests')\n");
  CHECK(!ut::pathExists(harness::projectDir("unit-tests") + "/build"));
}

TEST("-dry-run links a test bundle into its host app as Xcode") {
  const ut::RunResult result =
      runIn({"-dry-run", "-alltargets", "ARCHS=arm64",
             "FRAMEWORK_SEARCH_PATHS=" + makeFramework()});
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "error:");
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release";
  const std::string bundle =
      build + "/Host.app/Contents/PlugIns/HostTests.xctest";
  CHECK_CONTAINS(result.out,
                 " -bundle_loader " + build + "/Host.app/Contents/MacOS/Host ");
  CHECK_CONTAINS(result.out,
                 " -Xlinker -rpath -Xlinker @loader_path/../Frameworks "
                 "-Xlinker -rpath -Xlinker @executable_path/../Frameworks ");
  CHECK_CONTAINS(result.out, " -Xlinker -needed_framework -Xlinker XCTest "
                             "-framework XCTest ");

  // The host is signed again, with the bundle inside.
  const size_t test = findStep(result.out, "CodeSign " + bundle + " ");
  const size_t host = result.out.rfind("\nCodeSign " + build + "/Host.app ");
  REQUIRE(test != std::string::npos);
  REQUIRE(host != std::string::npos);
  CHECK(test < host);
}

TEST("-dry-run of a test bundle for iOS") {
  const ut::RunResult result = runIn(
      {"-dry-run", "-alltargets", "-sdk", "iphoneos", "CODE_SIGNING_ALLOWED=NO",
       "FRAMEWORK_SEARCH_PATHS=" + makeFramework()});
  CHECK_EQ(result.exitCode, 0);
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release-iphoneos";
  CHECK_CONTAINS(result.out, " -bundle_loader " + build + "/Host.app/Host ");
  CHECK_CONTAINS(result.out, "/Host.app/PlugIns/HostTests.xctest/HostTests ");
  CHECK_CONTAINS(result.out, " -Xlinker -rpath -Xlinker @executable_path/"
                             "Frameworks ");
}

TEST("-showBuildSettings of a test bundle") {
  const ut::RunResult result = runIn({"-showBuildSettings", "-alltargets"});
  CHECK_EQ(result.exitCode, 0);
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release";

  for (const std::string &line :
       {std::string(
            "    PACKAGE_TYPE = com.apple.package-type.bundle.unit-test\n"),
        std::string("    PRODUCT_BUNDLE_PACKAGE_TYPE = BNDL\n"),
        std::string("    ENABLE_TESTING_SEARCH_PATHS = YES\n"),
        "    TEST_HOST = " + build + "/Host.app/Contents/MacOS/Host\n",
        "    TARGET_BUILD_DIR = " + build + "/Host.app/Contents/PlugIns\n"})
    CHECK_CONTAINS(result.out, line);
}
