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
  // Apple's: 1326 bytes with Xcode 26.6, one less with the shorter build of
  // Xcode 27.3.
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
  CHECK_EQ(text.size(), 1325u);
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
  CHECK_EQ(dict["DTXcode"].string, "2730");
  CHECK_EQ(dict["DTXcodeBuild"].string, "27C47");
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
  // GenTool (1222 bytes) of genplist. The build of Xcode 27.3 is one byte
  // shorter.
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
  CHECK_EQ(text.size(), 1557u);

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
  CHECK_EQ(text.size(), 1221u);
  dict = readPlist(out);
  CHECK(dict["CFBundlePackageType"].type == plist::Value::NONE);
  CHECK_EQ(dict["CFBundleExecutable"].string, "GenTool");
}

TEST("the generated keys of an iOS app") {
  // As Apple's xcodebuild 26.6 wrote them for ios-app with -sdk iphoneos
  // and these INFOPLIST_KEY_ settings on the command line.
  settings::Table table;
  table.push("PLATFORM_NAME", "iphoneos");
  table.push("PRODUCT_BUNDLE_PACKAGE_TYPE", "APPL");
  table.push("INFOPLIST_KEY_UISupportedInterfaceOrientations",
             "UIInterfaceOrientationPortrait "
             "UIInterfaceOrientationLandscapeLeft");
  table.push("INFOPLIST_KEY_UISupportedInterfaceOrientations_iPad",
             "UIInterfaceOrientationPortrait");
  table.push("INFOPLIST_KEY_UILaunchScreen_Generation", "YES");
  table.push("INFOPLIST_KEY_UIApplicationSupportsIndirectInputEvents",
             "YES");
  plist::Value dict = plist::makeDict();
  std::string error;
  CHECK(exec::addGeneratedInfoPlistKeys(
      dict, table, "com.apple.product-type.application", error));
  CHECK_EQ(getKeys(dict),
           "CFBundleInfoDictionaryVersion,CFBundlePackageType,"
           "UIApplicationSupportsIndirectInputEvents,"
           "UISupportedInterfaceOrientations,"
           "UISupportedInterfaceOrientations~ipad,UILaunchScreen,"
           "LSRequiresIPhoneOS");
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

// Processes a source as an app for a platform and returns the result.
plist::Value process(
    const std::string &source, const std::string &platform,
    const std::vector<std::pair<std::string, std::string>> &settings) {
  settings::Table table;
  table.push("PLATFORM_NAME", platform);

  for (const auto &setting : settings)
    table.push(setting.first, setting.second);

  const std::string in = ut::tmpDir() + "/In.plist";
  const std::string out = ut::tmpDir() + "/Out.plist";
  std::string error;
  REQUIRE(ut::writeFile(in, source));
  REQUIRE(exec::processInfoPlist(
      {in, "-producttype", "com.apple.product-type.application",
       "-genpkginfo", ut::tmpDir() + "/PkgInfo", "-expandbuildsettings",
       "-platform", platform, "-o", out},
      table, error));
  return readPlist(out);
}

TEST("the types of the INFOPLIST_KEY_ settings") {
  // A name that Xcode does not know gives no key, and flags are YES or
  // anything else.
  const plist::Value dict = process(
      "{}", "macosx",
      {{"GENERATE_INFOPLIST_FILE", "YES"},
       {"INFOPLIST_KEY_NSCameraUsageDescription", "YES"},
       {"INFOPLIST_KEY_CFBundleDisplayName", ""},
       {"INFOPLIST_KEY_LSUIElement", "maybe"},
       {"INFOPLIST_KEY_UIRequiredDeviceCapabilities", "arm64 'a b'"},
       {"INFOPLIST_KEY_MyKey", "1"},
       {"INFOPLIST_KEY_UIApplicationSceneManifest_Generation", "YES"}});
  CHECK_EQ(dict["NSCameraUsageDescription"].string, "YES");
  CHECK_EQ(dict["CFBundleDisplayName"].type, plist::Value::STRING);
  REQUIRE(dict["LSUIElement"].type == plist::Value::BOOLEAN);
  CHECK(!dict["LSUIElement"].boolean);
  REQUIRE(dict["UIRequiredDeviceCapabilities"].size() == 2u);
  CHECK_EQ(dict["UIRequiredDeviceCapabilities"][1].string, "a b");
  CHECK(!dict["MyKey"].isString());
  const plist::Value &manifest = dict["UIApplicationSceneManifest"];
  CHECK(manifest["UIApplicationSupportsMultipleScenes"].boolean);
  CHECK(manifest["UISceneConfigurations"].isDict());
}

TEST("the settings are merged with the source") {
  const std::string prefix = "INFOPLIST_KEY_";
  const std::vector<std::pair<std::string, std::string>> settings = {
      {"GENERATE_INFOPLIST_FILE", "YES"},
      {prefix + "CFBundleDisplayName", "name"},
      {prefix + "UIRequiredDeviceCapabilities", "b c c"},
      {prefix + "UISupportedInterfaceOrientations", "d"},
      {prefix + "UILaunchScreen_Generation", "YES"}};
  plist::Value dict = process(
      "{ CFBundleDisplayName = 1; UIRequiredDeviceCapabilities = (a, b);"
      " UILaunchScreen = {UILaunchScreen = {y = 2;}; x = 1;};"
      " LSMinimumSystemVersion = (a); CFBundleIdentifier = \"org.x.y\"; }",
      "macosx", settings);
  CHECK(!dict["CFBundleIdentifier"].isString());
  CHECK_EQ(dict["CFBundleDisplayName"].string, "name");
  CHECK_EQ(dict["UIRequiredDeviceCapabilities"].size(), 4u);
  CHECK_EQ(dict["UILaunchScreen"]["x"].string, "1");
  CHECK_EQ(dict["UILaunchScreen"]["UILaunchScreen"].size(), 0u);
  CHECK(dict["LSMinimumSystemVersion"].isArray());
  dict = process("{ UIRequiredDeviceCapabilities = {a = 1;}; }", "macosx",
                 settings);
  CHECK(dict["UIRequiredDeviceCapabilities"]["b"].boolean);

  static const struct {
    const char *source;
    const char *error;
  } Errors[] = {
      {"{ CFBundleDisplayName = (a); }",
       "tried to merge string value for key 'CFBundleDisplayName' onto array "
       "value"},
      {"{ UISupportedInterfaceOrientations = a; }",
       "tried to merge array value for key 'UISupportedInterfaceOrientations' "
       "onto string value"},
      {"{ UILaunchScreen = a; }",
       "tried to merge dictionary value for key 'UILaunchScreen' onto string "
       "value"},
  };

  settings::Table table;

  for (const auto &setting : settings)
    table.push(setting.first, setting.second);

  for (const auto &test : Errors) {
    const std::string in = ut::tmpDir() + "/bad.plist";
    std::string error;
    REQUIRE(ut::writeFile(in, test.source));
    CHECK(!exec::processInfoPlist({in, "-platform", "macosx", "-o",
                                   ut::tmpDir() + "/out"},
                                  table, error));
    CHECK_EQ(error, test.error);
  }
}

TEST("keys without a value or for another platform are removed") {
  const std::string source =
      "{ CFBundleVersion = \"$(NONE)\"; CFBundleSpokenName = \"\";"
      " LSRequiresIPhoneOS = 1; LSUIElement = 1; }";
  plist::Value dict = process(source, "macosx", {});
  CHECK(!dict["CFBundleVersion"].isString());
  CHECK(dict["CFBundleSpokenName"].isString());
  CHECK(!dict["LSRequiresIPhoneOS"].isString());
  CHECK(dict["LSUIElement"].isString());
  dict = process(source, "iphoneos", {});
  CHECK(dict["LSRequiresIPhoneOS"].isString());
  CHECK(!dict["LSUIElement"].isString());
}

TEST("strings instead of a list or a flag for iOS are replaced") {
  const plist::Value dict = process(
      "{ UIDeviceFamily = \"\"; LSRequiresIPhoneOS = \"\"; DTXcode = \"\";"
      " \"UISupportedInterfaceOrientations~ipad\" = (a); }",
      "iphonesimulator",
      {{"GENERATE_INFOPLIST_FILE", "YES"},
       {"TARGETED_DEVICE_FAMILY", "1"},
       {"XCODE_VERSION_ACTUAL", "2660"},
       {"INFOPLIST_KEY_UISupportedInterfaceOrientations_iPad", ""}});
  REQUIRE(dict["UIDeviceFamily"].isArray());
  CHECK_EQ(dict["UIDeviceFamily"][0].string, "1");
  CHECK_EQ(dict["LSRequiresIPhoneOS"].type, plist::Value::BOOLEAN);
  CHECK_EQ(dict["DTXcode"].type, plist::Value::NONE);
  CHECK_EQ(dict["UISupportedInterfaceOrientations~ipad"].size(), 1u);
}

TEST("the settings of a device replace what the source has") {
  const auto processApp = [](const std::string &source,
                             const std::string &families) {
    const std::string in = ut::tmpDir() + "/ios.plist";
    const std::string out = ut::tmpDir() + "/ios-out.plist";
    settings::Table table;
    std::string error;
    table.push("DEPLOYMENT_TARGET_SETTING_NAME", "IPHONEOS_DEPLOYMENT_TARGET");
    table.push("IPHONEOS_DEPLOYMENT_TARGET", "15.0");
    table.push("INFOPLIST_ENFORCE_MINIMUM_OS", "YES");
    table.push("TARGETED_DEVICE_FAMILY", families);
    REQUIRE(ut::writeFile(in, source));
    REQUIRE(exec::processInfoPlist(
        {in, "-producttype", "com.apple.product-type.application", "-platform",
         "iphoneos", "-requiredArchitecture", "arm64", "-o", out},
        table, error));
    return readPlist(out);
  };
  const auto getItems = [](const plist::Value &list) {
    std::string items;

    for (const plist::Value &item : list.values)
      items += item.string + " ";

    return items;
  };

  plist::Value dict = processApp(
      "{ CFBundlePackageType = APPL; MinimumOSVersion = 14;"
      " UIDeviceFamily = (2); UIRequiredDeviceCapabilities = (armv7, gps); }",
      "1,2,6");
  CHECK_EQ(dict["MinimumOSVersion"].string, "15.0");
  CHECK_EQ(dict["LSMinimumSystemVersion"].string, "15.0");
  CHECK_EQ(getItems(dict["UIDeviceFamily"]), "1 2 ");
  CHECK_EQ(getItems(dict["UIRequiredDeviceCapabilities"]), "arm64 gps ");
  dict = processApp(
      "{ MinimumOSVersion = 17.0; LSMinimumSystemVersion = 10.0;"
      " UIRequiredDeviceCapabilities = (armv7s, x86_64, armv6, arm64e, arm64,"
      " i386, gps); }", "3 1");
  CHECK_EQ(dict["MinimumOSVersion"].string, "17.0");
  CHECK_EQ(dict["LSMinimumSystemVersion"].string, "10.0");
  CHECK_EQ(getItems(dict["UIDeviceFamily"]), "1 ");
  CHECK_EQ(getItems(dict["UIRequiredDeviceCapabilities"]),
           "armv6 arm64 i386 gps ");
  dict = processApp("{ UIRequiredDeviceCapabilities = {armv7 = 1; x = 0;}; }",
                    "4");
  CHECK_EQ(getItems(dict["UIDeviceFamily"]), "1 2 ");
  CHECK_EQ(dict["LSMinimumSystemVersion"].type, plist::Value::NONE);
  CHECK_EQ(dict["UIRequiredDeviceCapabilities"].size(), 2u);
  CHECK(dict["UIRequiredDeviceCapabilities"]["arm64"].boolean);
}

TEST("the later one of LSMinimumSystemVersion and the deployment target") {
  const std::vector<std::pair<std::string, std::string>> settings = {
      {"DEPLOYMENT_TARGET_SETTING_NAME", "MACOSX_DEPLOYMENT_TARGET"},
      {"MACOSX_DEPLOYMENT_TARGET", "11.0"}};
  const auto getMinimum = [&](const std::string &version) {
    return process("{ LSMinimumSystemVersion = \"" + version + "\"; }",
                   "macosx", settings)["LSMinimumSystemVersion"]
        .string;
  };
  CHECK_EQ(getMinimum("10.13"), "11.0");
  CHECK_EQ(getMinimum(""), "11.0");
  CHECK_EQ(getMinimum("9.0"), "11.0");
  CHECK_EQ(getMinimum("11"), "11");
  CHECK_EQ(getMinimum("12.1"), "12.1");

  std::string error;
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bad.plist",
                        "{ LSMinimumSystemVersion = abc; }"));
  settings::Table table;
  CHECK(!exec::processInfoPlist({ut::tmpDir() + "/bad.plist", "-platform",
                                 "macosx", "-o", ut::tmpDir() + "/out"},
                                table, error));
  CHECK_EQ(error, "LSMinimumSystemVersion 'abc' is not a valid version.");
}

TEST("the codes in PkgInfo have four characters") {
  std::string codes;
  process("{ CFBundlePackageType = APP; CFBundleSignature = abcd; }",
          "macosx", {});
  REQUIRE(ut::readFile(ut::tmpDir() + "/PkgInfo", codes));
  CHECK_EQ(codes, "????abcd");
}

TEST("an iOS Simulator app gets LSRequiresIPhoneOS") {
  // Apple's xcodebuild 26.6 adds it for ios-app with -sdk iphonesimulator
  // and GENERATE_INFOPLIST_FILE = YES, not without generation.
  settings::Table table;
  std::string error;
  table.push("PLATFORM_NAME", "iphonesimulator");
  plist::Value dict = plist::makeDict();
  CHECK(exec::addGeneratedInfoPlistKeys(
      dict, table, "com.apple.product-type.application", error));
  CHECK(dict["LSRequiresIPhoneOS"].type == plist::Value::BOOLEAN);
  CHECK(dict["LSRequiresIPhoneOS"].boolean);

  settings::Table mac;
  mac.push("PLATFORM_NAME", "macosx");
  dict = plist::makeDict();
  CHECK(exec::addGeneratedInfoPlistKeys(
      dict, mac, "com.apple.product-type.application", error));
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
  std::string error;
  CHECK(exec::addGeneratedInfoPlistKeys(
      dict, table, "com.apple.product-type.application", error));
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

TEST("the Info.plist of a Mac Catalyst app") {
  const auto process = [](const std::string &families) {
    const settings::Table table =
        makeTable("catalyst",
                  {{"SDKROOT", "macosx"},
                   {"SDK_VARIANT", "iosmac"},
                   {"TARGETED_DEVICE_FAMILY", families}},
                  "capp");
    const std::string source = ut::tmpDir() + "/source.plist";
    const std::string out = ut::tmpDir() + "/out.plist";
    REQUIRE(ut::writeFile(source, "<plist><dict/></plist>"));
    std::string error;
    REQUIRE(exec::processInfoPlist(
        {source, "-producttype", "com.apple.product-type.application",
         "-platform", "macosx", "-o", out},
        table, error));
    return readPlist(out);
  };

  const plist::Value dict = process("1,2");
  CHECK_EQ(dict["LSMinimumSystemVersion"].string, "12.0");
  CHECK(dict["MinimumOSVersion"].type == plist::Value::NONE);
  CHECK(dict["NSSupportsAutomaticTermination"].type == plist::Value::BOOLEAN);
  CHECK(dict["NSSupportsSuddenTermination"].type == plist::Value::BOOLEAN);
  REQUIRE(dict["UIDeviceFamily"].size() == 1);
  CHECK_EQ(dict["UIDeviceFamily"][0].string, "2");

  for (const char *families : {"6", "2,6", "1", ""}) {
    ut::Context context(families);
    const plist::Value other = process(families);
    REQUIRE(other["UIDeviceFamily"].size() == 1);
    CHECK_EQ(other["UIDeviceFamily"][0].string, "6");
  }
}

TEST("the device families of a Mac Catalyst framework") {
  const auto process = [](const std::string &families) {
    const settings::Table table =
        makeTable("catalyst",
                  {{"SDKROOT", "macosx"},
                   {"SDK_VARIANT", "iosmac"},
                   {"TARGETED_DEVICE_FAMILY", families}},
                  "cfw");
    const std::string source = ut::tmpDir() + "/source.plist";
    const std::string out = ut::tmpDir() + "/out.plist";
    REQUIRE(ut::writeFile(source, "<plist><dict/></plist>"));
    std::string error;
    REQUIRE(exec::processInfoPlist(
        {source, "-producttype", "com.apple.product-type.framework",
         "-platform", "macosx", "-o", out},
        table, error));
    std::string result;
    const plist::Value dict = readPlist(out);
    CHECK(dict["NSSupportsSuddenTermination"].type == plist::Value::NONE);

    for (size_t i = 0; i < dict["UIDeviceFamily"].size(); ++i)
      result += dict["UIDeviceFamily"][i].string;

    return result;
  };

  CHECK_EQ(process("1,2,3,4,5,6,7"), "26");
  CHECK_EQ(process("1,2"), "2");
  CHECK_EQ(process("6"), "6");
  CHECK_EQ(process("1"), "6");
}
