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


#include "sdk/sdk.h"

#include <cstdlib>
#include <string>
#include <vector>

#include "common/plist/plist.h"
#include "common/util/file.h"
#include "common/json/json.h"
#include "util/process.h"

namespace sdk {
namespace {

std::string trim(const std::string &text) {
  const size_t start = text.find_first_not_of(" \t\r\n");

  if (start == std::string::npos)
    return std::string();

  return text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}

bool readSettingsJSON(const std::string &file, SDK &sdk) {
  util::Bytes data;
  json::Value root;

  if (!util::readFile(file, data) ||
      !json::parse(util::toString(data), root) || !root.isObject())
    return false;

  sdk.canonicalName = root["CanonicalName"].string;
  sdk.version = root["Version"].string;
  sdk.displayName = root["DisplayName"].string;
  return true;
}

bool readSettingsPlist(const std::string &file, SDK &sdk) {
  util::Bytes data;
  plist::Value root;

  if (!util::readFile(file, data) ||
      !plist::parse(util::toString(data), root) || !root.isDict())
    return false;

  sdk.canonicalName = root["CanonicalName"].string;
  sdk.version = root["Version"].string;
  sdk.displayName = root["DisplayName"].string;
  return true;
}

} // unnamed namespace

const std::vector<Platform> &getPlatforms() {
  static const std::vector<Platform> Platforms = {
      {"macosx", "macOS", "macOS", "", "MACOSX_DEPLOYMENT_TARGET", "macos",
       "", "arm64 x86_64", "i386", "arm64 x86_64 i386",
       "arm64 arm64e i386 x86_64", "x86_64", "macosx"},
      {"iphoneos", "iOS", "iOS", "-iphoneos", "IPHONEOS_DEPLOYMENT_TARGET",
       "ios", "", "arm64", "armv7", "armv7 arm64", "arm64 arm64e armv7 armv7s",
       "arm64", "iphoneos iphonesimulator"},
      {"iphonesimulator", "iOS Simulator", "iOS", "-iphonesimulator",
       "IPHONEOS_DEPLOYMENT_TARGET", "ios", "simulator", "arm64 x86_64",
       "i386", "arm64 x86_64 i386", "arm64 x86_64 i386", "x86_64",
       "iphoneos iphonesimulator"},
      {"appletvos", "tvOS", "tvOS", "-appletvos", "TVOS_DEPLOYMENT_TARGET",
       "tvos", "", "arm64", "", "arm64", "arm64 arm64e", "arm64",
       "appletvos appletvsimulator"},
      {"appletvsimulator", "tvOS Simulator", "tvOS", "-appletvsimulator",
       "TVOS_DEPLOYMENT_TARGET", "tvos", "simulator", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 x86_64", "x86_64",
       "appletvos appletvsimulator"},
      {"watchos", "watchOS", "watchOS", "-watchos",
       "WATCHOS_DEPLOYMENT_TARGET", "watchos", "", "arm64_32 arm64",
       "armv7k", "armv7k arm64_32 arm64", "arm64_32 arm64 armv7k", "arm64_32",
       "watchos watchsimulator"},
      {"watchsimulator", "watchOS Simulator", "watchOS", "-watchsimulator",
       "WATCHOS_DEPLOYMENT_TARGET", "watchos", "simulator", "arm64 x86_64",
       "i386", "arm64 x86_64 i386", "arm64 x86_64 i386", "x86_64",
       "watchos watchsimulator"},
      {"xros", "visionOS", "visionOS", "-xros", "XROS_DEPLOYMENT_TARGET",
       "xros", "", "arm64", "", "arm64", "arm64", "arm64",
       "xros xrsimulator"},
      {"xrsimulator", "visionOS Simulator", "visionOS", "-xrsimulator",
       "XROS_DEPLOYMENT_TARGET", "xros", "simulator", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 x86_64", "arm64", "xros xrsimulator"},
      {"driverkit", "DriverKit", "DriverKit", "",
       "DRIVERKIT_DEPLOYMENT_TARGET", "driverkit", "", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 arm64e x86_64", "x86_64", "driverkit"},
  };

  return Platforms;
}

const Platform *findPlatform(const std::string &name) {
  for (const Platform &platform : getPlatforms()) {
    if (name == platform.name)
      return &platform;
  }

  return nullptr;
}

std::string getPlatformName(const std::string &sdkName) {
  size_t end = sdkName.size();

  while (end > 0 && ((sdkName[end - 1] >= '0' && sdkName[end - 1] <= '9') ||
                     sdkName[end - 1] == '.'))
    --end;

  return sdkName.substr(0, end);
}

bool readSDK(const std::string &path, SDK &sdk, std::string &error) {
  sdk = SDK();
  sdk.path = path;
  sdk.platform = nullptr;

  if (!readSettingsJSON(util::joinPath(path, "SDKSettings.json"), sdk) &&
      !readSettingsPlist(util::joinPath(path, "SDKSettings.plist"), sdk)) {
    error = "cannot read SDKSettings.json or SDKSettings.plist of " + path;
    return false;
  }

  util::Bytes data;
  plist::Value version;

  if (util::readFile(util::joinPath(path, "System/Library/CoreServices/"
                                          "SystemVersion.plist"),
                     data) &&
      plist::parse(util::toString(data), version))
    sdk.productBuildVersion = version["ProductBuildVersion"].string;

  sdk.platform = findPlatform(getPlatformName(sdk.canonicalName));

  if (!sdk.platform) {
    error = "the SDK " + path + " has the unknown canonical name '" +
            sdk.canonicalName + "'";
    return false;
  }

  return true;
}

bool findSDK(const std::string &nameOrPath, SDK &sdk, std::string &error) {
  if (!nameOrPath.empty() && nameOrPath[0] == '/')
    return readSDK(nameOrPath, sdk, error);

  std::string output;
  int exitCode;

  if (!util::captureOutput(
          {"xcrun", "--sdk", nameOrPath, "--show-sdk-path"}, output,
          exitCode) ||
      exitCode != 0 || trim(output).empty()) {
    error = "SDK \"" + nameOrPath + "\" cannot be located.";
    return false;
  }

  return readSDK(trim(output), sdk, error);
}

std::string formatVersionNumber(const std::string &version,
                                int components) {
  long parts[3] = {0, 0, 0};
  size_t start = 0;

  for (int i = 0; i < 3 && start <= version.size(); ++i) {
    const size_t dot = version.find('.', start);
    const std::string part = version.substr(
        start, dot == std::string::npos ? std::string::npos : dot - start);

    if (i < components)
      parts[i] = strtol(part.c_str(), nullptr, 10);

    if (dot == std::string::npos)
      break;

    start = dot + 1;
  }

  return std::to_string(parts[0] * 10000 + parts[1] * 100 + parts[2]);
}

} // namespace sdk
