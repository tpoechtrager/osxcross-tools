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

// Builds that would leave something out say so: an error before the first
// step when the product would be missing or not work, else a warning.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir("unsupported"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

ut::RunResult runTool(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  std::vector<std::string> all = {"-scheme", "tool", "-derivedDataPath",
                                  ut::tmpDir() + "/dd"};
  all.insert(all.end(), args.begin(), args.end());
  return harness::runProgram(all, harness::projectDir("tool"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

// The tool project with a macOS SDK whose range is 12.0 to 27.3.99.
ut::RunResult runWithRange(const std::string &deploymentTarget) {
  const std::string bin = harness::makeFakeSDKs();
  REQUIRE(ut::writeFile(
      harness::fakeSDKPath("macosx") + "/SDKSettings.json",
      "{\"CanonicalName\": \"macosx26.5\", \"Version\": \"26.5\", "
      "\"SupportedTargets\": {\"macosx\": {"
      "\"MinimumDeploymentTarget\": \"12.0\", "
      "\"MaximumDeploymentTarget\": \"27.3.99\"}}}"));
  return harness::runProgram(
      {"-target", "tool", "-dry-run", "SYMROOT=" + ut::tmpDir() + "/sym",
       "OBJROOT=" + ut::tmpDir() + "/obj",
       "MACOSX_DEPLOYMENT_TARGET=" + deploymentTarget},
      harness::projectDir("tool"), {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("a deployment target below the range of the SDK gives one warning") {
  const ut::RunResult result = runWithRange("10.9");
  CHECK_EQ(result.exitCode, 0);
  const std::string warning =
      harness::projectDir("tool") +
      "/tool.xcodeproj: warning: The macOS deployment target "
      "'MACOSX_DEPLOYMENT_TARGET' is set to 10.9, but the range of supported "
      "deployment target versions is 12.0 to 27.3.x. (in target 'tool' from "
      "project 'tool')\n";
  CHECK_CONTAINS(result.out, warning);
  CHECK_EQ(result.out.find(warning), result.out.rfind(warning));
}

TEST("a deployment target at the limit of the SDK gives no warning") {
  const ut::RunResult result = runWithRange("12.0");
  CHECK_EQ(result.exitCode, 0);
  CHECK(result.out.find("deployment target") == std::string::npos);
}

TEST("an SDK without a range gives no deployment target warning") {
  const ut::RunResult result =
      runTool({"-dry-run", "MACOSX_DEPLOYMENT_TARGET=10.9"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(result.out.find("deployment target") == std::string::npos);
}

TEST("a product type that cannot be built is an error") {
  const ut::RunResult result = runIn({"-target", "UITests"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: the product type "
                 "'com.apple.product-type.bundle.ui-testing' is not supported "
                 "(in target 'UITests' from project 'unsupported')\n");
  CHECK(!ut::pathExists(harness::projectDir("unsupported") + "/build"));
}

TEST("phases and files that are left out give a warning") {
  const ut::RunResult result = runIn({"-target", "Phases", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  const std::string dir = harness::projectDir("unsupported");
  CHECK_CONTAINS(result.out, "warning: the Rez build phase is not run, its "
                             "files are not built, such as " +
                                 dir + "/types.r (in target 'Phases'");
  CHECK_CONTAINS(result.out, "warning: the AppleScript build phase is not run");
  CHECK_CONTAINS(result.out,
                 "warning: the Copy Files phase 'Copy Odd' has an unknown "
                 "destination (dstSubfolderSpec 99), its files are not copied");
  CHECK_CONTAINS(result.out, "warning: " + dir +
                                 "/data.in is copied as it is, the build rule "
                                 "'Data rule' is not run");
  CHECK_CONTAINS(result.out,
                 "warning: " + dir +
                     "/logo.icon: "
                     "folder.iconcomposer.icon is not compiled, it is "
                     "copied as it is (in target 'Phases'");
}

TEST("Swift packages give a warning") {
  const ut::RunResult packages = runIn({"-target", "Phases", "-dry-run"});
  CHECK_CONTAINS(packages.out,
                 "warning: Swift packages are not supported, these products "
                 "are not built or linked: Algorithms (in target 'Phases'");
}

TEST("an -xcconfig file that does not exist fails the build") {
  const ut::RunResult result = runTool({"-xcconfig", "nope.xcconfig"});
  const std::string dir = harness::projectDir("tool");
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, dir +
                                 "/tool.xcodeproj:1:1: error: Unable to "
                                 "open file '" +
                                 dir +
                                 "/nope.xcconfig' "
                                 "referenced by xcodebuild -xcconfig flag "
                                 "or OverridingXCConfigPath user default.\n");
  CHECK_EQ(result.err, "** BUILD FAILED **\n\n");

  // -showBuildSettings ignores it, as Apple's does.
  const ut::RunResult show =
      runTool({"-xcconfig", "nope.xcconfig", "-showBuildSettings"});
  CHECK_EQ(show.exitCode, 0);
}

TEST("-arch without a valid architecture gives Xcode's warning") {
  const ut::RunResult result = runTool({"-arch", "nope", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "warning: None of the architectures in ARCHS (nope) are "
                 "valid. Consider setting ARCHS to $(ARCHS_STANDARD) or "
                 "updating it to include at least one value from VALID_ARCHS "
                 "(arm64, arm64e, ");
}

TEST("-destination keys that have no effect give a warning or an error") {
  const ut::RunResult ignored =
      runTool({"-destination", "platform=macOS,name=Nope,id=0000", "-dry-run"});
  CHECK_EQ(ignored.exitCode, 0);
  CHECK_CONTAINS(ignored.err, "xcodebuild: warning: the name=Nope of "
                              "-destination has no effect");
  CHECK_CONTAINS(ignored.err, "xcodebuild: warning: the id=0000 of");

  const ut::RunResult mine =
      runTool({"-destination", "platform=macOS,name=My Mac", "-dry-run"});
  CHECK_EQ(mine.err, "");

  for (const char *destination :
       {"platform=macOS,variant=Mac Catalyst", "platform=macOS,arch=nope",
        "platform=macOS,foo=bar"}) {
    const ut::RunResult result =
        runTool({"-destination", destination, "-dry-run"});
    CHECK_EQ(result.exitCode, 70);
    CHECK_CONTAINS(result.err, "Unable to find a destination matching");
  }
}

TEST("several -destination build one after the other") {
  const ut::RunResult result =
      runTool({"-destination", "platform=macOS,arch=arm64", "-destination",
               "platform=macOS,arch=x86_64", "-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "-target arm64-apple-macos");
  CHECK_CONTAINS(result.out, "-target x86_64-apple-macos");

  const ut::RunResult show =
      runTool({"-destination", "platform=macOS", "-destination",
               "platform=macOS", "-showBuildSettings"});
  CHECK_EQ(show.exitCode, 64);
  CHECK_CONTAINS(show.err, "You must specify exactly one -destination "
                           "argument.");
}

TEST("settings without effect give a warning") {
  const ut::RunResult result = runTool(
      {"-dry-run", "TOOLCHAINS=swift",
       "PROVISIONING_PROFILE_SPECIFIER=x"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "warning: TOOLCHAINS has no effect, the build "
                             "runs the tools that xcrun finds (in target "
                             "'tool'");
  // Ad-hoc signatures need no profile.
  CHECK_NOT_CONTAINS(result.out, "PROVISIONING_PROFILE_SPECIFIER has");
}

TEST("OTHER_CODE_SIGN_FLAGS go to codesign") {
  const ut::RunResult result =
      runTool({"-dry-run", "OTHER_CODE_SIGN_FLAGS=--prefix org.x."});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "codesign --force --sign - --prefix org.x. --entitlements ");
}
