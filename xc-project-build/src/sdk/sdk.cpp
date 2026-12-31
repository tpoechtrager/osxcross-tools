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


#include "sdk/sdk.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace sdk {
namespace {

// The Mac Catalyst entries of SDKSettings.json or SDKSettings.plist.
template <typename Value>
void readCatalystSupport(const Value &root, CatalystSupport &support) {
  const Value &target = root["SupportedTargets"]["iosmac"];
  support.defaultTarget = target["DefaultDeploymentTarget"].string;
  support.minimumTarget = target["MinimumDeploymentTarget"].string;
  support.maximumTarget = target["MaximumDeploymentTarget"].string;
  const Value &versions = root["VersionMap"]["iOSMac_macOS"];

  // Only a dictionary has a key for each value.
  for (size_t i = 0; i < versions.keys.size(); ++i)
    support.macOSVersions[versions.keys[i]] = versions.values[i].string;
}

// Settings is json::Value or plist::Value.
template <typename Settings>
void readDeploymentRange(const Settings &root, SDK &sdk) {
  const Settings &target =
      root["SupportedTargets"][getPlatformName(sdk.canonicalName).c_str()];
  sdk.minimumDeploymentTarget = target["MinimumDeploymentTarget"].string;
  sdk.maximumDeploymentTarget = target["MaximumDeploymentTarget"].string;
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
  readCatalystSupport(root, sdk.catalyst);
  readDeploymentRange(root, sdk);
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
  readCatalystSupport(root, sdk.catalyst);
  readDeploymentRange(root, sdk);
  return true;
}

} // unnamed namespace

const std::vector<Platform> &getPlatforms() {
  static const std::vector<Platform> Platforms = {
      {"macosx", "macOS", "macOS", "", "MACOSX_DEPLOYMENT_TARGET", "macos",
       "", "arm64 x86_64", "i386", "arm64 x86_64 i386",
       "arm64 arm64e i386 x86_64", "x86_64", "macosx", "", "macos"},
      {"iphoneos", "iOS", "iOS", "-iphoneos", "IPHONEOS_DEPLOYMENT_TARGET",
       "ios", "", "arm64", "armv7", "armv7 arm64", "arm64 arm64e armv7 armv7s",
       "arm64", "iphoneos iphonesimulator", "", "ios"},
      {"iphonesimulator", "iOS Simulator", "iOS", "-iphonesimulator",
       "IPHONEOS_DEPLOYMENT_TARGET", "ios", "simulator", "arm64 x86_64",
       "i386", "arm64 x86_64 i386", "arm64 x86_64 i386", "x86_64",
       "iphoneos iphonesimulator", "", "ios"},
      {"appletvos", "tvOS", "tvOS", "-appletvos", "TVOS_DEPLOYMENT_TARGET",
       "tvos", "", "arm64", "", "arm64", "arm64 arm64e", "arm64",
       "appletvos appletvsimulator", "", "tvos"},
      {"appletvsimulator", "tvOS Simulator", "tvOS", "-appletvsimulator",
       "TVOS_DEPLOYMENT_TARGET", "tvos", "simulator", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 x86_64", "x86_64",
       "appletvos appletvsimulator", "", "tvos"},
      {"watchos", "watchOS", "watchOS", "-watchos",
       "WATCHOS_DEPLOYMENT_TARGET", "watchos", "", "arm64_32 arm64",
       "armv7k", "armv7k arm64_32 arm64", "arm64_32 arm64 armv7k", "arm64_32",
       "watchos watchsimulator", "", "watchos"},
      {"watchsimulator", "watchOS Simulator", "watchOS", "-watchsimulator",
       "WATCHOS_DEPLOYMENT_TARGET", "watchos", "simulator", "arm64 x86_64",
       "i386", "arm64 x86_64 i386", "arm64 x86_64 i386", "x86_64",
       "watchos watchsimulator", "", "watchos"},
      {"xros", "visionOS", "visionOS", "-xros", "XROS_DEPLOYMENT_TARGET",
       "xros", "", "arm64", "", "arm64", "arm64", "arm64",
       "xros xrsimulator", "", "xros"},
      {"xrsimulator", "visionOS Simulator", "visionOS", "-xrsimulator",
       "XROS_DEPLOYMENT_TARGET", "xros", "simulator", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 x86_64", "arm64", "xros xrsimulator", "", "xros"},
      {"driverkit", "DriverKit", "DriverKit", "",
       "DRIVERKIT_DEPLOYMENT_TARGET", "driverkit", "", "arm64 x86_64", "",
       "arm64 x86_64", "arm64 arm64e x86_64", "x86_64", "driverkit", "",
       "driverkit"},
  };

  return Platforms;
}

const Platform &getCatalystPlatform() {
  static const Platform Catalyst = [] {
    Platform platform = *findPlatform("macosx");
    platform.effectiveName = "-maccatalyst";
    platform.deploymentSetting = "IPHONEOS_DEPLOYMENT_TARGET";
    platform.tripleSystem = "ios";
    platform.tripleEnvironment = "macabi";
    platform.variant = "maccatalyst";
    platform.platformFilter = "maccatalyst";
    return platform;
  }();
  return Catalyst;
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
  // The version map gives the macOS deployment target of a Mac Catalyst
  // build, for iOS versions without an entry that of the oldest one.
  sdk.catalyst.available =
      !sdk.catalyst.defaultTarget.empty() &&
      sdk.catalyst.macOSVersions.count(sdk.catalyst.minimumTarget) != 0 &&
      util::isDirectory(util::joinPath(path, "System/iOSSupport"));

  if (!sdk.platform) {
    error = "the SDK " + path + " has the unknown canonical name '" +
            sdk.canonicalName + "'";
    return false;
  }

  return true;
}

bool findSDK(const std::string &nameOrPath, SDK &sdk, std::string &error) {
  if (platform::isAbsolutePath(nameOrPath))
    return readSDK(nameOrPath, sdk, error);

  std::string output;
  int exitCode;

  if (!platform::captureOutput(
          {"xcrun", "--sdk", nameOrPath, "--show-sdk-path"}, output,
          exitCode) ||
      exitCode != 0 || util::trimSpace(output).empty()) {
    error = "SDK \"" + nameOrPath + "\" cannot be located.";
    return false;
  }

  return readSDK(util::trimSpace(output), sdk, error);
}

std::vector<SDK> listSDKs() {
  std::set<std::string> dirs;
  std::set<std::string> seen;
  std::vector<SDK> sdks;

  const auto add = [&](const std::string &path) {
    SDK sdk;
    std::string error;

    if (seen.insert(util::getRealPath(path)).second &&
        readSDK(path, sdk, error))
      sdks.push_back(sdk);
  };

  for (const Platform &platform : getPlatforms()) {
    SDK sdk;
    std::string error;

    if (findSDK(platform.name, sdk, error))
      dirs.insert(util::getDirName(sdk.path));
  }

  for (const std::string &dir : dirs) {
    std::vector<std::string> names;
    util::listDirectory(dir, names);
    std::sort(names.begin(), names.end());

    for (const std::string &name : names) {
      const std::string path = util::joinPath(dir, name);

      if (util::endsWith(name, ".sdk") && !util::isSymlink(path))
        add(path);
    }
  }

  std::stable_sort(sdks.begin(), sdks.end(), [](const SDK &a, const SDK &b) {
    // Byte order is that of -showsdks: DriverKit, iOS, ..., watchOS.
    const std::string nameA = a.platform->displayName;
    const std::string nameB = b.platform->displayName;

    if (nameA != nameB)
      return nameA < nameB;

    return strtod(a.version.c_str(), nullptr) <
           strtod(b.version.c_str(), nullptr);
  });
  return sdks;
}

bool isVersionAtLeast(const std::string &version, const std::string &other) {
  size_t pos = 0;
  size_t otherPos = 0;

  if (version.empty())
    return false;

  while (pos < version.size() || otherPos < other.size()) {
    const size_t end = std::min(version.find('.', pos), version.size());
    const size_t otherEnd = std::min(other.find('.', otherPos), other.size());
    const long part = strtol(version.substr(pos, end - pos).c_str(), nullptr,
                             10);
    const long otherPart =
        strtol(other.substr(otherPos, otherEnd - otherPos).c_str(), nullptr,
               10);

    if (part != otherPart)
      return part > otherPart;

    pos = std::min(end + 1, version.size());
    otherPos = std::min(otherEnd + 1, other.size());
  }

  return true;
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
