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


// -version, -showsdks, -license, -help and -usage, which need no project.
// The formats are those of Apple's xcodebuild 27.3; -version without -sdk
// and -license are those of the xcodebuild of OSXCross.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runWithSDKs(const std::vector<std::string> &args) {
  return harness::runProgram(args, "",
                             {"PATH=" + harness::makeFakeSDKs() +
                              ":/usr/bin:/bin"});
}

std::string getSDKBlock() {
  const std::string path = harness::fakeSDKPath("macosx");
  return "MacOSX26.5.sdk -  (macosx26.5)\n"
         "SDKVersion: 26.5\n"
         "Path: " + path + "\n"
         "PlatformVersion: 26.5\n"
         "PlatformPath: " + ut::tmpDir() + "\n"
         "ProductBuildVersion: 25F70\n\n";
}

} // unnamed namespace

TEST("info: -version names the Xcode of the settings") {
  const ut::RunResult result = runWithSDKs({"-version", "Path"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, std::string("Xcode 27.3\nBuild version 27C47\n"));
}

TEST("info: -version -sdk prints the block of the SDK or the values") {
  ut::RunResult result = runWithSDKs({"-version", "-sdk", "macosx"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, getSDKBlock());

  result = runWithSDKs({"-sdk", "macosx", "-version", "ProductBuildVersion",
                        "NoSuchField", "SDKVersion"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, std::string("25F70\n26.5\n"));

  result = runWithSDKs({"-version", "-sdk", "nosuch"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "xcodebuild: error: SDK \"nosuch\" cannot be "
                             "located.");
}

TEST("info: -version -sdk without a name prints every SDK") {
  const ut::RunResult result = runWithSDKs({"-version", "-sdk"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "iPhoneOS26.5.sdk -  (iphoneos26.5)\n");
  CHECK_CONTAINS(result.out, getSDKBlock());
}

TEST("info: -sdk without a value needs -version") {
  const ut::RunResult result = runWithSDKs({"-list", "-sdk"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "option '-sdk' requires an argument");
}

TEST("info: -showsdks lists the SDKs of each platform") {
  ut::RunResult result = runWithSDKs({"-showsdks"});
  CHECK_EQ(result.exitCode, 0);
  // The SDKs of the test have no DisplayName; the name takes 30 columns.
  const std::string name(30, ' ');
  CHECK_EQ(result.out, "iOS SDKs:\n\t" + name + "\t-sdk iphoneos26.5\n\n"
                       "macOS SDKs:\n\t" + name + "\t-sdk macosx26.5\n\n"
                       "watchOS SDKs:\n\t" + name +
                       "\t-sdk watchos26.5\n\n"
                       "watchOS Simulator SDKs:\n\t" + name +
                       "\t-sdk watchsimulator26.5\n\n");

  result = runWithSDKs({"-showsdks", "-json"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\"canonicalName\" : \"macosx26.5\"");
  CHECK_CONTAINS(result.out, "\"isBaseSdk\" : true");
  CHECK_CONTAINS(result.out, "\"productBuildVersion\" : \"25F70\"");
}

TEST("info: -license check succeeds, accept says that nothing is accepted") {
  ut::RunResult result = runWithSDKs({"-license", "check"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out + result.err, std::string());

  result = runWithSDKs({"-license", "accept"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, std::string());
  CHECK_CONTAINS(result.err, "no Xcode here");
  CHECK_CONTAINS(result.err, "nothing was changed");

  result = runWithSDKs({"-license"});
  CHECK_EQ(result.exitCode, 64);
}

TEST("info: -usage and -help print to standard output") {
  ut::RunResult result = runWithSDKs({"-usage"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out.substr(0, 23), std::string("Usage: xc-project-build"));
  CHECK(result.out.find("Options:") == std::string::npos);

  result = runWithSDKs({"-help"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Options:");
  CHECK_CONTAINS(result.out, "-showsdks");
}
