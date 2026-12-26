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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/plan.h"

#include "test-framework/test.h"

namespace {

void addDirectory(extract::Index &index, const std::string &app,
                  const std::string &platform, const std::string &name,
                  bool libcxx, uint64_t bytes) {
  extract::SdkDirectory directory;
  directory.app = app;
  directory.platform = platform;
  directory.name = name;
  directory.hasLibcxxVersion = libcxx;
  directory.bytes = bytes;
  index.directories.push_back(directory);
}

void addLink(extract::Index &index, const std::string &app,
             const std::string &platform, const std::string &name,
             const std::string &target) {
  extract::SdkLink link;
  link.app = app;
  link.platform = platform;
  link.name = name;
  link.target = target;
  index.links.push_back(link);
}

extract::Index sample() {
  extract::Index index;
  index.apps.push_back("Xcode.app");
  addDirectory(index, "Xcode.app", "MacOSX", "MacOSX.sdk", true, 100);
  addLink(index, "Xcode.app", "MacOSX", "MacOSX27.3.sdk", "MacOSX.sdk");
  addLink(index, "Xcode.app", "MacOSX", "MacOSX27.sdk", "MacOSX.sdk");
  addDirectory(index, "Xcode.app", "iPhoneOS", "iPhoneOS.sdk", false, 50);
  addLink(index, "Xcode.app", "iPhoneOS", "iPhoneOS27.3.sdk", "iPhoneOS.sdk");
  addDirectory(index, "Xcode.app", "WatchOS", "WatchOS.sdk", true, 5);
  return index;
}

} // unnamed namespace

TEST("chooseApp prefers an application without beta") {
  CHECK_EQ(extract::chooseApp({}), "");
  CHECK_EQ(extract::chooseApp({"Xcode.app"}), "Xcode.app");
  CHECK_EQ(extract::chooseApp({"Xcode-beta.app"}), "Xcode-beta.app");
  CHECK_EQ(extract::chooseApp({"Xcode-beta.app", "Xcode.app"}), "Xcode.app");
  CHECK_EQ(extract::chooseApp({"Xcode_9.app", "Xcode-beta.app", "Xcode.app"}),
           "Xcode.app");
  CHECK_EQ(extract::chooseApp({"Xcode-beta2.app", "Xcode-beta1.app"}),
           "Xcode-beta1.app");
}

TEST("the plan names the tarballs and says what is added") {
  extract::Index index = sample();
  extract::Plan plan;
  std::string error;
  REQUIRE(extract::makePlan(index, {"MacOSX", "iPhoneOS", "AppleTVOS"},
                            {"MacOSX"}, plan, error));
  CHECK_EQ(plan.app, "Xcode.app");
  REQUIRE(plan.outputs.size() == 2);
  CHECK_EQ(plan.outputs[0].name, "MacOSX27.3.sdk");
  CHECK_EQ(plan.outputs[0].fileName, "MacOSX27.3.sdk.tar.xz");
  CHECK_EQ(plan.outputs[0].directory, 0u);
  CHECK(!plan.outputs[0].libcxx);
  CHECK(plan.outputs[0].man);
  CHECK_EQ(plan.outputs[0].bytes, 100u);
  CHECK_EQ(plan.outputs[1].name, "iPhoneOS27.3.sdk");
  CHECK(plan.outputs[1].libcxx);
  CHECK(!plan.outputs[1].man);
  CHECK_EQ(plan.outputs[1].directory, 1u);
}

TEST("the plan refuses names that are not file names") {
  for (const char *bad : {"MacOSX10.1\\..\\x.sdk", "MacOSX10.1:x.sdk"}) {
    extract::Index index;
    index.apps.push_back("Xcode.app");
    addDirectory(index, "Xcode.app", "MacOSX", bad, false, 1);
    extract::Plan plan;
    std::string error;
    CHECK(!extract::makePlan(index, {"MacOSX"}, {"MacOSX"}, plan, error));
    CHECK_CONTAINS(error, "is not a file name");
  }

  // A package of an old image.
  extract::Index index;
  extract::PackageFile package;
  package.name = "MacOSX10.6\\..\\x.pkg";
  index.packages.push_back(package);
  extract::Plan plan;
  std::string error;
  CHECK(!extract::makePlan(index, {"MacOSX"}, {"MacOSX"}, plan, error));
  CHECK_CONTAINS(error, "is not a file name");
}

TEST("an SDK without a version in a link is not packaged") {
  extract::Index index = sample();
  extract::Plan plan;
  std::string error;
  REQUIRE(extract::makePlan(index, {"WatchOS"}, {}, plan, error));
  CHECK(plan.outputs.empty());
}

TEST("the plan fails without an SDK of a required platform") {
  extract::Index index = sample();
  index.directories.erase(index.directories.begin());
  index.links.erase(index.links.begin(), index.links.begin() + 2);
  extract::Plan plan;
  std::string error;
  CHECK(!extract::makePlan(index, {"MacOSX", "iPhoneOS"}, {"MacOSX"}, plan,
                           error));
  CHECK_EQ(error, "no SDK of macOS found");
  REQUIRE(extract::makePlan(index, {"MacOSX", "iPhoneOS"}, {}, plan, error));
  CHECK_EQ(plan.outputs.size(), 1u);

  // All of them are named, in the order of the platforms.
  CHECK(!extract::makePlan(index, {"XROS", "iPhoneOS", "MacOSX", "AppleTVOS"},
                           {"AppleTVOS", "iPhoneOS", "MacOSX", "XROS"}, plan,
                           error));
  CHECK_EQ(error, "no SDK of xros, macOS, tvos found");
}

TEST("only the SDKs of the chosen application are used") {
  extract::Index index = sample();
  index.apps.push_back("Xcode-beta.app");
  addDirectory(index, "Xcode-beta.app", "MacOSX", "MacOSX.sdk", true, 7);
  addLink(index, "Xcode-beta.app", "MacOSX", "MacOSX28.0.sdk", "MacOSX.sdk");
  extract::Plan plan;
  std::string error;
  REQUIRE(extract::makePlan(index, {"MacOSX"}, {"MacOSX"}, plan, error));
  REQUIRE(plan.outputs.size() == 1);
  CHECK_EQ(plan.outputs[0].name, "MacOSX27.3.sdk");

  index.apps.erase(index.apps.begin());
  REQUIRE(extract::makePlan(index, {"MacOSX"}, {"MacOSX"}, plan, error));
  CHECK_EQ(plan.app, "Xcode-beta.app");
  CHECK_EQ(plan.outputs[0].name, "MacOSX28.0.sdk");
  CHECK_EQ(plan.outputs[0].directory, 3u);
}

TEST("no application is an error") {
  extract::Index index;
  extract::Plan plan;
  std::string error;
  CHECK(!extract::makePlan(index, {"MacOSX"}, {"MacOSX"}, plan, error));
  CHECK_CONTAINS(error, "Xcode application");
}
