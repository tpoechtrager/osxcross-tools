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


// The Info.plist of a bundle (src/exec/info-plist.h). The expected keys
// and values are those of the products of Apple's xcodebuild 26.6 for the
// app and ios-app projects.

#include <string>
#include <vector>

#include "build/settings.h"
#include "exec/info-plist.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

settings::Table makeTable(
    const std::string &name,
    const std::vector<std::pair<std::string, std::string>> &overrides,
    const std::string &targetName = std::string()) {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(harness::projectDir(name) + "/" + name +
                                   ".xcodeproj",
                               project, error));
  build::Request request;
  request.configuration = "Debug";
  request.overrides = overrides;
  request.user = "tester";
  request.home = "/home/tester";
  request.nativeArch = "x86_64";
  build::TargetSettings result;
  const project::Target *target =
      project.findTarget(targetName.empty() ? name : targetName);
  REQUIRE(target);
  REQUIRE(build::makeSettings(project, *target, request, result, error));
  return result.table;
}

plist::Value readPlist(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  plist::Value value;
  REQUIRE(plist::parse(data, value));
  return value;
}

std::string getKeys(const plist::Value &dict) {
  std::string keys;

  for (const std::string &key : dict.keys)
    keys += (keys.empty() ? "" : ",") + key;

  return keys;
}

} // unnamed namespace

TEST("the Info.plist and PkgInfo of a macOS app") {
  // The build of the Mac that measured, so that the file has the size of
  // Apple's.
  const settings::Table table = makeTable(
      "app", {{"MAC_OS_X_PRODUCT_BUILD_VERSION", "25A5279m"}});
  const std::string out = ut::tmpDir() + "/Info.plist";
  const std::string pkgInfo = ut::tmpDir() + "/PkgInfo";
  std::string error;
  REQUIRE(exec::processInfoPlist(
      {harness::projectDir("app") + "/Info.plist", "-producttype",
       "com.apple.product-type.application", "-genpkginfo", pkgInfo,
       "-expandbuildsettings", "-platform", "macosx", "-o", out},
      table, error));

  std::string text;
  REQUIRE(ut::readFile(out, text));
  CHECK_EQ(text.size(), 1326u);
  CHECK_CONTAINS(text, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");

  const plist::Value dict = readPlist(out);
  CHECK_EQ(dict["BuildMachineOSBuild"].string, "25A5279m");
  CHECK_EQ(dict["CFBundleDevelopmentRegion"].string, "en");
  CHECK_EQ(dict["CFBundleExecutable"].string, "app");
  CHECK_EQ(dict["CFBundleIdentifier"].string, "org.example.app");
  CHECK_EQ(dict["CFBundleName"].string, "app");
  CHECK_EQ(dict["CFBundleSupportedPlatforms"][0].string, "MacOSX");
  CHECK_EQ(dict["CFBundleSupportedPlatforms"].size(), 1u);
  CHECK_EQ(dict["DTCompiler"].string, "com.apple.compilers.llvm.clang.1_0");
  CHECK_EQ(dict["DTPlatformBuild"].string, "25F70");
  CHECK_EQ(dict["DTPlatformName"].string, "macosx");
  CHECK_EQ(dict["DTPlatformVersion"].string, "26.5");
  CHECK_EQ(dict["DTSDKBuild"].string, "25F70");
  CHECK_EQ(dict["DTSDKName"].string, "macosx26.5");
  CHECK_EQ(dict["DTXcode"].string, "2660");
  CHECK_EQ(dict["DTXcodeBuild"].string, "17F113");
  CHECK_EQ(dict["LSMinimumSystemVersion"].string, "11.0");
  CHECK_EQ(dict["NSPrincipalClass"].string, "NSApplication");
  CHECK_EQ(dict.size(), 20u);

  std::string type;
  REQUIRE(ut::readFile(pkgInfo, type));
  CHECK_EQ(type, "APPL????");
}

// Writes the empty property list that Xcode generates the Info.plist from
// (181 bytes in Apple's build of genplist).
std::string writeEmptyPlist() {
  const std::string path = ut::tmpDir() + "/empty.plist";
  REQUIRE(ut::writeFile(
      path, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist "
            "PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/"
            "DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\">\n"
            "<dict/>\n</plist>\n"));
  return path;
}

TEST("the generated Info.plist of an app and of a tool") {
  // As Apple's xcodebuild 26.6 wrote them for GenApp (1558 bytes) and
  // GenTool (1222 bytes) of genplist.
  settings::Table table = makeTable(
      "genplist", {{"MAC_OS_X_PRODUCT_BUILD_VERSION", "25A5279m"}}, "GenApp");
  const std::string out = ut::tmpDir() + "/Info.plist";
  std::string error;
  REQUIRE(exec::processInfoPlist(
      {writeEmptyPlist(), "-producttype", "com.apple.product-type.application",
       "-genpkginfo", ut::tmpDir() + "/PkgInfo", "-expandbuildsettings",
       "-platform", "macosx", "-o", out},
      table, error));
  std::string text;
  REQUIRE(ut::readFile(out, text));
  CHECK_EQ(text.size(), 1558u);

  plist::Value dict = readPlist(out);
  CHECK_EQ(getKeys(dict),
           "BuildMachineOSBuild,CFBundleDevelopmentRegion,"
           "CFBundleDisplayName,CFBundleExecutable,CFBundleIdentifier,"
           "CFBundleInfoDictionaryVersion,CFBundleName,CFBundlePackageType,"
           "CFBundleShortVersionString,CFBundleSupportedPlatforms,"
           "CFBundleVersion,DTCompiler,DTPlatformBuild,DTPlatformName,"
           "DTPlatformVersion,DTSDKBuild,DTSDKName,DTXcode,DTXcodeBuild,"
           "LSApplicationCategoryType,LSMinimumSystemVersion,"
           "NSHumanReadableCopyright,NSPrincipalClass");
  CHECK_EQ(dict["CFBundleDisplayName"].string, "Gen App");
  CHECK_EQ(dict["CFBundlePackageType"].string, "APPL");
  CHECK_EQ(dict["CFBundleShortVersionString"].string, "1.2");
  CHECK_EQ(dict["CFBundleVersion"].string, "3");
  CHECK_EQ(dict["NSPrincipalClass"].string, "NSApplication");

  table = makeTable("genplist",
                    {{"MAC_OS_X_PRODUCT_BUILD_VERSION", "25A5279m"}},
                    "GenTool");
  REQUIRE(exec::processInfoPlist(
      {writeEmptyPlist(), "-producttype", "com.apple.product-type.tool",
       "-expandbuildsettings", "-platform", "macosx", "-o", out},
      table, error));
  REQUIRE(ut::readFile(out, text));
  CHECK_EQ(text.size(), 1222u);
  dict = readPlist(out);
  CHECK(dict["CFBundlePackageType"].type == plist::Value::NONE);
  CHECK_EQ(dict["CFBundleExecutable"].string, "GenTool");
}

TEST("the generated keys of an iOS app") {
  // As Apple's xcodebuild 26.6 wrote them for ios-app with -sdk iphoneos
  // and these INFOPLIST_KEY_ settings on the command line.
  settings::Table table;
  table.push("PLATFORM_NAME", "iphoneos");
  table.push("INFOPLIST_KEY_UISupportedInterfaceOrientations",
             "UIInterfaceOrientationPortrait "
             "UIInterfaceOrientationLandscapeLeft");
  table.push("INFOPLIST_KEY_UISupportedInterfaceOrientations_iPad",
             "UIInterfaceOrientationPortrait");
  table.push("INFOPLIST_KEY_UILaunchScreen_Generation", "YES");
  table.push("INFOPLIST_KEY_UIApplicationSupportsIndirectInputEvents",
             "YES");
  plist::Value dict = plist::makeDict();
  exec::addGeneratedInfoPlistKeys(dict, table,
                                  "com.apple.product-type.application");
  CHECK_EQ(getKeys(dict),
           "CFBundleInfoDictionaryVersion,CFBundlePackageType,"
           "UIApplicationSupportsIndirectInputEvents,UILaunchScreen,"
           "UISupportedInterfaceOrientations,"
           "UISupportedInterfaceOrientations~ipad,LSRequiresIPhoneOS");
  CHECK(dict["LSRequiresIPhoneOS"].type == plist::Value::BOOLEAN);
  const plist::Value &orientations = dict["UISupportedInterfaceOrientations"];
  REQUIRE(orientations.size() == 2u);
  CHECK_EQ(orientations[1].string, "UIInterfaceOrientationLandscapeLeft");
  CHECK_EQ(dict["UISupportedInterfaceOrientations~ipad"].size(), 1u);
  const plist::Value &screen = dict["UILaunchScreen"];
  CHECK(screen.type == plist::Value::DICT);
  CHECK(screen["UILaunchScreen"].type == plist::Value::DICT);
  CHECK_EQ(screen["UILaunchScreen"].size(), 0u);
}

TEST("an iOS Simulator app gets LSRequiresIPhoneOS") {
  // Apple's xcodebuild 26.6 adds it for ios-app with -sdk iphonesimulator
  // and GENERATE_INFOPLIST_FILE = YES, not without generation.
  settings::Table table;
  table.push("PLATFORM_NAME", "iphonesimulator");
  plist::Value dict = plist::makeDict();
  exec::addGeneratedInfoPlistKeys(dict, table,
                                  "com.apple.product-type.application");
  CHECK(dict["LSRequiresIPhoneOS"].type == plist::Value::BOOLEAN);
  CHECK(dict["LSRequiresIPhoneOS"].boolean);

  settings::Table mac;
  mac.push("PLATFORM_NAME", "macosx");
  dict = plist::makeDict();
  exec::addGeneratedInfoPlistKeys(dict, mac,
                                  "com.apple.product-type.application");
  CHECK(dict["LSRequiresIPhoneOS"].type == plist::Value::NONE);
}

TEST("generated keys replace those of the source") {
  // As in Apple's output for ios-app with GENERATE_INFOPLIST_FILE = YES:
  // its Info.plist has UILaunchScreen = {} and both versions, the project
  // has no MARKETING_VERSION and CURRENT_PROJECT_VERSION.
  settings::Table table;
  table.push("PLATFORM_NAME", "iphoneos");
  table.push("EXECUTABLE_NAME", "ios-app");
  table.push("INFOPLIST_KEY_UILaunchScreen_Generation", "YES");
  plist::Value dict = plist::makeDict();
  dict.set("CFBundleExecutable", plist::makeString("old"));
  dict.set("CFBundleShortVersionString", plist::makeString("1.0"));
  dict.set("CFBundleVersion", plist::makeString("1"));
  dict.set("UILaunchScreen", plist::makeDict());
  exec::addGeneratedInfoPlistKeys(dict, table,
                                  "com.apple.product-type.application");
  CHECK_EQ(dict["CFBundleExecutable"].string, "ios-app");
  CHECK(dict["CFBundleShortVersionString"].type == plist::Value::NONE);
  CHECK(dict["CFBundleVersion"].type == plist::Value::NONE);
  CHECK_EQ(dict["UILaunchScreen"]["UILaunchScreen"].type, plist::Value::DICT);
}

TEST("without the build of the Mac, BuildMachineOSBuild is left out") {
  const settings::Table table = makeTable("app", {});
  plist::Value dict = plist::makeDict();
  exec::addInfoPlistKeys(dict, table, "macosx", {});
  CHECK_EQ(getKeys(dict),
           "CFBundleSupportedPlatforms,DTCompiler,DTPlatformBuild,"
           "DTPlatformName,DTPlatformVersion,DTSDKBuild,DTSDKName,DTXcode,"
           "DTXcodeBuild,LSMinimumSystemVersion");
}

TEST("keys that the source sets") {
  // Measured with PlPre of plist-cases: CFBundleSupportedPlatforms and
  // DTSDKName of the source stay, LSMinimumSystemVersion is replaced.
  const settings::Table table = makeTable("app", {});
  plist::Value dict = plist::makeDict();
  plist::Value platforms = plist::makeArray();
  platforms.append(plist::makeString("FooOS"));
  dict.set("CFBundleSupportedPlatforms", platforms);
  dict.set("DTSDKName", plist::makeString("mine"));
  dict.set("LSMinimumSystemVersion", plist::makeString("10.9"));
  exec::addInfoPlistKeys(dict, table, "macosx", {});
  CHECK_EQ(dict["CFBundleSupportedPlatforms"][0].string, "FooOS");
  CHECK_EQ(dict["DTSDKName"].string, "mine");
  CHECK_EQ(dict["LSMinimumSystemVersion"].string, "11.0");
}

TEST("the Info.plist of an iOS app") {
  const settings::Table table = makeTable(
      "ios-app", {{"PLATFORM_PRODUCT_BUILD_VERSION", "23F81a"},
                  {"SDK_PRODUCT_BUILD_VERSION", "23F81a"}});
  const std::string out = ut::tmpDir() + "/Info.plist";
  std::string error;
  REQUIRE(exec::processInfoPlist(
      {harness::projectDir("ios-app") + "/Info.plist", "-producttype",
       "com.apple.product-type.application", "-expandbuildsettings",
       "-format", "binary", "-platform", "iphoneos", "-requiredArchitecture",
       "arm64", "-o", out},
      table, error));

  std::string text;
  REQUIRE(ut::readFile(out, text));
  CHECK_EQ(text.substr(0, 8), "bplist00");
  const plist::Value dict = readPlist(out);
  CHECK_EQ(dict["CFBundleSupportedPlatforms"][0].string, "iPhoneOS");
  CHECK_EQ(dict["DTPlatformName"].string, "iphoneos");
  CHECK_EQ(dict["DTSDKName"].string, "iphoneos26.5");
  CHECK_EQ(dict["DTSDKBuild"].string, "23F81a");
  CHECK_EQ(dict["MinimumOSVersion"].string, "15.0");
  REQUIRE(dict["UIDeviceFamily"].size() == 2);
  CHECK_EQ(dict["UIDeviceFamily"][0].string, "1");
  CHECK_EQ(dict["UIDeviceFamily"][1].string, "2");
  CHECK_EQ(dict["UIDeviceFamily"][1].type, plist::Value::INTEGER);
  CHECK_EQ(dict["UIRequiredDeviceCapabilities"][0].string, "arm64");
  CHECK_EQ(dict["UILaunchScreen"].type, plist::Value::DICT);
  CHECK(dict["LSMinimumSystemVersion"].type == plist::Value::NONE);
}

TEST("a source that cannot be read") {
  const settings::Table table = makeTable("app", {});
  std::string error;
  CHECK(!exec::processInfoPlist({ut::tmpDir() + "/missing.plist",
                                 "-platform", "macosx", "-o",
                                 ut::tmpDir() + "/out.plist"},
                                table, error));
  CHECK_CONTAINS(error, "unable to read input file");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bad.plist", "not a plist"));
  CHECK(!exec::processInfoPlist(
      {ut::tmpDir() + "/bad.plist", "-o", ut::tmpDir() + "/out.plist"}, table,
      error));
  CHECK_CONTAINS(error, "unable to read the property list");
}
