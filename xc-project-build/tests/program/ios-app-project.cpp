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



// -showBuildSettings of the ios-app project: an iOS application with
// SDKROOT = iphoneos. The expected values are those that Apple's xcodebuild
// 26.6 printed for it (the iPhoneOS SDK there is version 26.5, like the
// fake SDK of the tests).

#include <string>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/settings.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

harness::SettingsResult showIOSApp(
    const std::vector<std::string> &args = std::vector<std::string>()) {
  std::vector<std::string> all = {"-project", "ios-app.xcodeproj", "-target",
                                  "ios-app", "-configuration", "Debug"};
  all.insert(all.end(), args.begin(), args.end());
  return harness::showBuildSettings("ios-app", all);
}

} // unnamed namespace

TEST("ios-app: an iOS application") {
  const harness::SettingsResult result = showIOSApp();
  REQUIRE(result.run.exitCode == 0);
  const std::string dir = harness::projectDir("ios-app");
  CHECK_EQ(result.get("PLATFORM_NAME"), "iphoneos");
  CHECK_EQ(result.get("SDKROOT"), harness::fakeSDKPath("iphoneos"));
  CHECK_EQ(result.get("SDK_NAME"), "iphoneos26.5");
  CHECK_EQ(result.get("EFFECTIVE_PLATFORM_NAME"), "-iphoneos");
  CHECK_EQ(result.get("SUPPORTED_PLATFORMS"), "iphoneos iphonesimulator");
  CHECK_EQ(result.get("IPHONEOS_DEPLOYMENT_TARGET"), "15.0");
  CHECK_EQ(result.get("LLVM_TARGET_TRIPLE_OS_VERSION"), "ios15.0");
  CHECK_EQ(result.get("BUILT_PRODUCTS_DIR"), dir + "/build/Debug-iphoneos");
  CHECK_EQ(result.get("ARCHS"), "arm64");
  CHECK_EQ(result.get("MACH_O_TYPE"), "mh_execute");
  CHECK_EQ(result.get("FULL_PRODUCT_NAME"), "ios-app.app");
  CHECK_EQ(result.get("CONTENTS_FOLDER_PATH"), "ios-app.app");
  CHECK_EQ(result.get("EXECUTABLE_PATH"), "ios-app.app/ios-app");
  CHECK_EQ(result.get("INFOPLIST_PATH"), "ios-app.app/Info.plist");
  CHECK_EQ(result.get("INFOPLIST_OUTPUT_FORMAT"), "binary");
  CHECK_EQ(result.get("DEBUG_INFORMATION_FORMAT"), "dwarf-with-dsym");
  CHECK_EQ(result.get("DEAD_CODE_STRIPPING"), "YES");
  CHECK_EQ(result.get("INSTALL_PATH"), "/Applications");
  CHECK_EQ(result.get("CODE_SIGNING_ALLOWED"), "NO");
  CHECK_EQ(result.get("TARGETED_DEVICE_FAMILY"), "1,2");
}

TEST("ios-app: only the architectures of the platform are used") {
  // x86_64 is not in VALID_ARCHS of iphoneos: -arch x86_64 leaves ARCHS and
  // ARCHS_BASE undefined, and with arm64 as well only arm64 stays.
  harness::SettingsResult result = showIOSApp({"-arch", "x86_64"});
  REQUIRE(result.run.exitCode == 0);
  CHECK_CONTAINS(result.run.out, "Build settings from command line:\n"
                                 "    ARCHS = x86_64\n");
  CHECK_EQ(result.get("ARCHS"), "<undefined>");
  CHECK_EQ(result.get("ARCHS_BASE"), "<undefined>");
  CHECK_EQ(result.get("VALID_ARCHS"), "arm64 arm64e armv7 armv7s");

  result = showIOSApp({"-arch", "arm64"});
  CHECK_EQ(result.get("ARCHS"), "arm64");
  CHECK_EQ(result.get("ARCHS_BASE"), "arm64");

  result = showIOSApp({"ARCHS=x86_64 arm64"});
  CHECK_EQ(result.get("ARCHS"), "arm64");
  CHECK_EQ(result.get("ARCHS_BASE"), "arm64");
}

TEST("ios-app: -sdk macosx builds the same target for macOS") {
  const harness::SettingsResult result = showIOSApp({"-sdk", "macosx"});
  REQUIRE(result.run.exitCode == 0);
  CHECK_EQ(result.get("PLATFORM_NAME"), "macosx");
  CHECK_EQ(result.get("SUPPORTED_PLATFORMS"), "macosx");
  CHECK_EQ(result.get("ARCHS"), "arm64 x86_64");
  CHECK_EQ(result.get("BUILT_PRODUCTS_DIR"),
           harness::projectDir("ios-app") + "/build/Debug");
  CHECK_EQ(result.get("IPHONEOS_DEPLOYMENT_TARGET"), "15.0");
}

// Runs xc-project-build in ios-app with an xcrun that knows only macosx, as on
// the Mac of the oracle, which has no iOS platform support installed.
ut::RunResult runMacOnly(const std::vector<std::string> &args) {
  harness::makeFakeSDKs();
  const std::string bin = ut::tmpDir() + "/mac-only";
  REQUIRE(ut::writeFile(bin + "/xcrun",
                        "#!/bin/sh\n[ \"$2\" = macosx ] && echo " +
                            harness::fakeSDKPath("macosx") + "\n",
                        0755));
  return harness::runProgram(args, harness::projectDir("ios-app"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

TEST("ios-app: a scheme for iOS has no destination without an iOS SDK") {
  // Measured: exit code 64 for -showBuildSettings and 70 for a build.
  ut::RunResult result =
      runMacOnly({"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                  "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.err,
           "xcodebuild: error: Could not configure request to show "
           "build settings: Found no destinations for the scheme "
           "'ios-app' and action build.\n");
  CHECK_NOT_CONTAINS(result.out, "Build settings for action");

  // The settings of the command line come first.
  result = runMacOnly({"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                       "-sdk", "iphoneos", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.out, "\n\nBuild settings from command line:\n"
                             "    SDKROOT = iphoneos\n\n");

  result = runMacOnly({"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                       "-derivedDataPath", ut::tmpDir() + "/dd", "build"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_EQ(result.err, "xcodebuild: error: Found no destinations for the "
                       "scheme 'ios-app' and action build.\n");
}

TEST("ios-app: -destination without an iOS SDK") {
  // Apple's message continues with the destinations that are not
  // installed, which xc-project-build does not know.
  ut::RunResult result = runMacOnly(
      {"-project", "ios-app.xcodeproj", "-scheme", "ios-app", "-destination",
       "generic/platform=iOS", "-showBuildSettings"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.err,
           "xcodebuild: error: Could not configure request to show build "
           "settings: Unable to find a destination matching the provided "
           "destination specifier:\n\t\t{ generic:1, platform:iOS }\n");

  result = runMacOnly({"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                       "-destination", "generic/platform=iOS",
                       "-derivedDataPath", ut::tmpDir() + "/dd", "build"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "xcodebuild: error: Unable to find a "
                             "destination matching the provided "
                             "destination specifier:\n");
}

TEST("ios-app: -destination selects the SDK of the platform") {
  harness::SettingsResult result = harness::showBuildSettings(
      "ios-app", {"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                  "-destination", "generic/platform=iOS"});
  CHECK_EQ(result.run.exitCode, 0);
  CHECK_EQ(result.get("ios-app", "SDKROOT"),
           harness::fakeSDKPath("iphoneos"));
  CHECK_EQ(result.get("ios-app", "ARCHS"), "arm64");
  CHECK_EQ(result.get("ios-app", "ONLY_ACTIVE_ARCH"), "NO");

  // Measured with the tool project: a generic macOS destination builds
  // every architecture, although Debug has ONLY_ACTIVE_ARCH = YES.
  result = harness::showBuildSettings(
      "tool", {"-scheme", "tool", "-destination", "generic/platform=macOS"});
  CHECK_EQ(result.run.exitCode, 0);
  CHECK_EQ(result.get("tool", "ONLY_ACTIVE_ARCH"), "NO");
  CHECK_EQ(result.get("tool", "ARCHS"), "arm64 x86_64");

  // macOS with an architecture: the scheme builds only that one.
  result = harness::showBuildSettings(
      "ios-app", {"-project", "ios-app.xcodeproj", "-scheme", "ios-app",
                  "-destination", "platform=macOS,arch=x86_64"});
  CHECK_EQ(result.run.exitCode, 0);
  CHECK_EQ(result.get("ios-app", "SDKROOT"), harness::fakeSDKPath("macosx"));
  CHECK_EQ(result.get("ios-app", "ARCHS"), "x86_64");
}

TEST("ios-app: a scheme for iOS shows its settings with an iOS SDK") {
  const harness::SettingsResult result = harness::showBuildSettings(
      "ios-app", {"-project", "ios-app.xcodeproj", "-scheme", "ios-app"});
  CHECK_EQ(result.run.exitCode, 0);
  CHECK_EQ(result.get("ios-app", "SDKROOT"),
           harness::fakeSDKPath("iphoneos"));
}
