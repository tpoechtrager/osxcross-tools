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


// SDKs and platforms (src/sdk/sdk.h). The SDKs here are directories with
// a hand-written SDKSettings file; the values for macosx and iphoneos are
// those that Apple's xcodebuild 26.6 shows.

#include <string>

#include "sdk/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeSDK(const std::string &name, const std::string &settings,
                    const std::string &file = "SDKSettings.json") {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path + "/" + file, settings));
  return path;
}

} // unnamed namespace

TEST("platforms") {
  const sdk::Platform *macos = sdk::findPlatform("macosx");
  REQUIRE(macos);
  CHECK_EQ(std::string(macos->displayName), "macOS");
  CHECK_EQ(std::string(macos->effectiveName), "");
  CHECK_EQ(std::string(macos->archsStandard), "arm64 x86_64");
  CHECK_EQ(std::string(macos->archs32And64Bit), "arm64 x86_64 i386");
  CHECK_EQ(std::string(macos->validArchs), "arm64 arm64e i386 x86_64");

  const sdk::Platform *ios = sdk::findPlatform("iphoneos");
  REQUIRE(ios);
  CHECK_EQ(std::string(ios->effectiveName), "-iphoneos");
  CHECK_EQ(std::string(ios->deploymentSetting), "IPHONEOS_DEPLOYMENT_TARGET");
  CHECK_EQ(std::string(ios->tripleSystem), "ios");
  CHECK_EQ(std::string(ios->supportedPlatforms), "iphoneos iphonesimulator");
  CHECK_EQ(std::string(ios->archs32And64Bit), "armv7 arm64");
  CHECK_EQ(std::string(ios->validArchs), "arm64 arm64e armv7 armv7s");

  CHECK(!sdk::findPlatform("beos"));
  CHECK_EQ(sdk::getPlatforms().size(), 10u);
}

TEST("platform names of SDK names") {
  CHECK_EQ(sdk::getPlatformName("macosx26.5"), "macosx");
  CHECK_EQ(sdk::getPlatformName("macosx"), "macosx");
  CHECK_EQ(sdk::getPlatformName("iphonesimulator18.0"), "iphonesimulator");
  CHECK_EQ(sdk::getPlatformName(""), "");
}

TEST("version numbers") {
  CHECK_EQ(sdk::formatVersionNumber("26.5", 3), "260500");
  CHECK_EQ(sdk::formatVersionNumber("26.5", 2), "260500");
  CHECK_EQ(sdk::formatVersionNumber("26.5", 1), "260000");
  CHECK_EQ(sdk::formatVersionNumber("10.13.4", 3), "101304");
  CHECK_EQ(sdk::formatVersionNumber("10.13.4", 2), "101300");
  CHECK_EQ(sdk::formatVersionNumber("", 3), "0");
}

TEST("an SDK with SDKSettings.json") {
  const std::string path = makeSDK(
      "MacOSX26.5.sdk",
      "{\"CanonicalName\": \"macosx26.5\", \"Version\": \"26.5\","
      " \"DisplayName\": \"macOS 26.5\"}");
  sdk::SDK found;
  std::string error;
  REQUIRE(sdk::readSDK(path, found, error));
  CHECK_EQ(found.path, path);
  CHECK_EQ(found.canonicalName, "macosx26.5");
  CHECK_EQ(found.version, "26.5");
  CHECK_EQ(found.displayName, "macOS 26.5");
  CHECK_EQ(found.productBuildVersion, "");
  REQUIRE(found.platform);
  CHECK_EQ(std::string(found.platform->name), "macosx");

  REQUIRE(ut::writeFile(path + "/System/Library/CoreServices/"
                               "SystemVersion.plist",
                        "<plist><dict><key>ProductBuildVersion</key>"
                        "<string>25F70</string></dict></plist>"));
  REQUIRE(sdk::readSDK(path, found, error));
  CHECK_EQ(found.productBuildVersion, "25F70");
}

TEST("an SDK with SDKSettings.plist") {
  const std::string path = makeSDK(
      "iPhoneOS9.0.sdk",
      "<plist><dict><key>CanonicalName</key><string>iphoneos9.0</string>"
      "<key>Version</key><string>9.0</string></dict></plist>",
      "SDKSettings.plist");
  sdk::SDK found;
  std::string error;
  REQUIRE(sdk::readSDK(path, found, error));
  CHECK_EQ(found.canonicalName, "iphoneos9.0");
  CHECK_EQ(std::string(found.platform->name), "iphoneos");
}

TEST("a version map that is not a dictionary") {
  sdk::SDK found;
  std::string error;
  const std::string json = makeSDK(
      "MacOSX26.5.sdk", "{\"CanonicalName\": \"macosx26.5\", \"VersionMap\": "
                        "{\"iOSMac_macOS\": [\"10.15\"]}}");
  REQUIRE(sdk::readSDK(json, found, error));
  CHECK(found.catalyst.macOSVersions.empty());

  const std::string plist = makeSDK(
      "MacOSX27.0.sdk",
      "<plist><dict><key>CanonicalName</key><string>macosx27.0</string>"
      "<key>VersionMap</key><dict><key>iOSMac_macOS</key>"
      "<array><string>10.15</string></array></dict></dict></plist>",
      "SDKSettings.plist");
  REQUIRE(sdk::readSDK(plist, found, error));
  CHECK(found.catalyst.macOSVersions.empty());
}

TEST("Mac Catalyst needs the macOS version of the oldest iOS") {
  const auto available = [](const std::string &versions) {
    const std::string path = makeSDK(
        "MacOSX26.5.sdk",
        "{\"CanonicalName\": \"macosx26.5\", \"SupportedTargets\": "
        "{\"iosmac\": {\"DefaultDeploymentTarget\": \"26.5\", "
        "\"MinimumDeploymentTarget\": \"13.1\", "
        "\"MaximumDeploymentTarget\": \"26.5.99\"}}" +
            versions + "}");
    REQUIRE(ut::writeFile(path + "/System/iOSSupport/.keep", ""));
    sdk::SDK found;
    std::string error;
    REQUIRE(sdk::readSDK(path, found, error));
    return found.catalyst.available;
  };

  CHECK(available(
      ", \"VersionMap\": {\"iOSMac_macOS\": {\"13.1\": \"10.15\"}}"));
  CHECK(!available(""));
  CHECK(!available(
      ", \"VersionMap\": {\"iOSMac_macOS\": {\"15.0\": \"12.0\"}}"));
}

TEST("SDKs that cannot be used") {
  sdk::SDK found;
  std::string error;
  CHECK(!sdk::readSDK(ut::tmpDir() + "/none", found, error));
  CHECK_EQ(error, "cannot read SDKSettings.json or SDKSettings.plist of " +
                      ut::tmpDir() + "/none");

  const std::string path =
      makeSDK("BeOS.sdk", "{\"CanonicalName\": \"beos5\"}");
  CHECK(!sdk::readSDK(path, found, error));
  CHECK_EQ(error, "the SDK " + path + " has the unknown canonical name "
                                      "'beos5'");
}

TEST("SDKs are found by name through xcrun") {
  const std::string path = makeSDK(
      "MacOSX26.5.sdk", "{\"CanonicalName\": \"macosx26.5\"}");
  ut::writeScript("xcrun", "[ \"$1 $2 $3\" = \"--sdk macosx --show-sdk-path\" "
                           "] || exit 1\necho " +
                               path);
  ut::ScopedEnv env("PATH", (ut::tmpDir() + ":/usr/bin:/bin").c_str());

  sdk::SDK found;
  std::string error;
  REQUIRE(sdk::findSDK("macosx", found, error));
  CHECK_EQ(found.path, path);
  REQUIRE(sdk::findSDK(path, found, error));
  CHECK_EQ(found.canonicalName, "macosx26.5");
  CHECK(!sdk::findSDK("iphoneos", found, error));
  CHECK_EQ(error, "SDK \"iphoneos\" cannot be located.");
}
