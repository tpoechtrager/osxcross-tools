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



#include "program/info.h"

#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "build/defaults.h"
#include "build/settings.h"
#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "program/xc-project-build.h"
#include "sdk/sdk.h"

namespace program {
namespace {

// The string values of the SDK's SystemVersion.plist, sorted by key.
std::map<std::string, std::string>
readSystemVersion(const std::string &sdkPath) {
  std::map<std::string, std::string> values;
  util::Bytes data;
  plist::Value root;

  if (!util::readFile(util::joinPath(sdkPath, "System/Library/CoreServices/"
                                              "SystemVersion.plist"),
                      data) ||
      !plist::parse(util::toString(data), root) || !root.isDict())
    return values;

  for (size_t i = 0; i < root.keys.size(); ++i) {
    if (root.values[i].isString())
      values[root.keys[i]] = root.values[i].string;
  }

  return values;
}

// The platform directory of an SDK inside Xcode, else the directory that
// holds the directory of the SDKs, as the xcodebuild of OSXCross reports.
std::string getPlatformPath(const std::string &sdkPath) {
  const size_t platform = sdkPath.find(".platform/");

  if (platform != std::string::npos)
    return sdkPath.substr(0, platform + 9);

  return util::getDirName(util::getDirName(sdkPath));
}

// The keys of -version -sdk in the order of Apple's block.
std::vector<std::pair<std::string, std::string>>
getSDKValues(const sdk::SDK &sdk) {
  std::vector<std::pair<std::string, std::string>> values = {
      {"SDKVersion", sdk.version},
      {"Path", sdk.path},
      {"PlatformVersion", sdk.version},
      {"PlatformPath", getPlatformPath(sdk.path)}};

  for (const auto &value : readSystemVersion(sdk.path))
    values.push_back(value);

  return values;
}

// The block of an SDK, or the values of the keys; an unknown key prints
// nothing.
void printSDK(const sdk::SDK &sdk, const std::vector<std::string> &keys) {
  const std::vector<std::pair<std::string, std::string>> values =
      getSDKValues(sdk);

  if (keys.empty()) {
    std::cout << util::getBaseName(sdk.path) << " - " << sdk.displayName
              << " (" << sdk.canonicalName << ")\n";

    for (const auto &value : values)
      std::cout << value.first << ": " << value.second << "\n";

    std::cout << std::endl;
    return;
  }

  for (const std::string &key : keys) {
    for (const auto &value : values) {
      if (value.first == key) {
        std::cout << value.second << std::endl;
        break;
      }
    }
  }
}

int printVersion(const Options &options) {
  // Without -sdk, the keys are ignored.
  if (options.sdk.empty() && !options.sdkVersions) {
    std::cout << "Xcode " << build::XcodeVersion << "\nBuild version "
              << build::XcodeBuildVersion << std::endl;
    return SUCCEEDED;
  }

  if (options.sdkVersions) {
    for (const sdk::SDK &sdk : sdk::listSDKs())
      printSDK(sdk, options.actions);

    return SUCCEEDED;
  }

  sdk::SDK sdk;
  std::string error;

  if (!sdk::findSDK(options.sdk, sdk, error)) {
    std::cerr << "xcodebuild: error: " << error << std::endl;
    return USAGE_ERROR;
  }

  printSDK(sdk, options.actions);
  return SUCCEEDED;
}

std::string formatSDKListJSON(const std::vector<sdk::SDK> &sdks) {
  plist::Value array = plist::makeArray();

  for (const sdk::SDK &sdk : sdks) {
    std::map<std::string, std::string> values;

    for (const auto &value : readSystemVersion(sdk.path)) {
      // The names of the keys of -showsdks -json.
      if (value.first == "ProductBuildVersion")
        values["productBuildVersion"] = value.second;
      else if (value.first == "ProductCopyright")
        values["productCopyright"] = value.second;
      else if (value.first == "ProductName")
        values["productName"] = value.second;
      else if (value.first == "ProductUserVisibleVersion")
        values["productUserVisibleVersion"] = value.second;
      else if (value.first == "ProductVersion")
        values["productVersion"] = value.second;
      else if (value.first == "iOSSupportVersion")
        values[value.first] = value.second;
    }

    values["canonicalName"] = sdk.canonicalName;
    values["displayName"] = sdk.displayName;
    values["platform"] = sdk.platform->name;
    values["platformPath"] = getPlatformPath(sdk.path);
    values["platformVersion"] = sdk.version;
    values["sdkPath"] = sdk.path;
    values["sdkVersion"] = sdk.version;
    plist::Value entry = plist::makeDict();

    for (const auto &value : values)
      entry.set(value.first, plist::makeString(value.second));

    entry.set("isBaseSdk", plist::makeBoolean(true));
    array.append(entry);
  }

  return json::write(array);
}

int showSDKs(const Options &options) {
  const std::vector<sdk::SDK> sdks = sdk::listSDKs();

  if (options.json) {
    std::cout << formatSDKListJSON(sdks);
    return SUCCEEDED;
  }

  std::string platform;

  for (const sdk::SDK &sdk : sdks) {
    if (platform != sdk.platform->displayName) {
      if (!platform.empty())
        std::cout << "\n";

      platform = sdk.platform->displayName;
      std::cout << platform << " SDKs:\n";
    }

    std::string name = sdk.displayName;
    name.resize(std::max(name.size(), static_cast<size_t>(30)), ' ');
    std::cout << "\t" << name << "\t-sdk " << sdk.canonicalName << "\n";
  }

  std::cout << std::endl;
  return SUCCEEDED;
}

// There is no Xcode here: nothing has to be agreed to, and nothing is
// recorded.
int license(const Options &options) {
  if (options.licenseAction == "check")
    return SUCCEEDED;

  if (options.licenseAction == "accept") {
    std::cerr << "xcodebuild: there is no Xcode here whose license could be "
                 "accepted; nothing was changed. The licenses of the SDKs "
                 "are not affected."
              << std::endl;
    return SUCCEEDED;
  }

  std::cerr << "xcodebuild: error: only '-license check' and '-license "
               "accept' are supported"
            << std::endl;
  return USAGE_ERROR;
}

// The generic destination of each platform; the ids and names of macOS and
// iOS are those of Xcode 27.3, the others follow them.
const struct {
  const char *platform;
  const char *entry;
} Destinations[] = {
    {"macosx", "platform:macOS, name:Any Mac"},
    {"iphoneos", "platform:iOS, id:dvtdevice-DVTiPhonePlaceholder-"
                 "iphoneos:placeholder, name:Any iOS Device"},
    {"iphonesimulator",
     "platform:iOS Simulator, id:dvtdevice-DVTiOSDeviceSimulatorPlaceholder-"
     "iphonesimulator:placeholder, name:Any iOS Simulator Device"},
    {"appletvos", "platform:tvOS, name:Any tvOS Device"},
    {"appletvsimulator",
     "platform:tvOS Simulator, name:Any tvOS Simulator Device"},
    {"watchos", "platform:watchOS, name:Any watchOS Device"},
    {"watchsimulator",
     "platform:watchOS Simulator, name:Any watchOS Simulator Device"},
    {"xros", "platform:visionOS, name:Any visionOS Device"},
    {"xrsimulator",
     "platform:visionOS Simulator, name:Any visionOS Simulator Device"},
    {"driverkit", "platform:DriverKit, name:Any DriverKit Host"},
};

} // unnamed namespace

bool formatDestinations(const Selection &selection, std::string &out,
                        std::string &error) {
  std::set<std::string> platforms;
  bool catalyst = false;

  // The platforms of the project, not those of the Mac Catalyst build that
  // may be chosen for it, which is added below.
  const build::Request request = getProjectRequest(selection.request);

  for (const SelectedTarget &selected : selection.targets) {
    build::TargetSettings settings;

    if (!build::makeSettings(*selected.project, *selected.target, request,
                             settings, error))
      return false;

    for (const std::string &platform : settings::splitList(
             settings.table.get("SUPPORTED_PLATFORMS")))
      platforms.insert(platform);

    if (settings.table.isYes("SUPPORTS_MACCATALYST")) {
      sdk::SDK found;
      std::string ignored;
      catalyst |= sdk::findSDK("macosx", found, ignored) &&
                  found.catalyst.available;
    }
  }

  out = "\n\n\tDestinations compatible with the \"" +
        selection.scheme->name + "\" scheme:\n";

  for (const auto &destination : Destinations) {
    sdk::SDK sdk;
    std::string ignored;

    if (platforms.count(destination.platform) &&
        sdk::findSDK(destination.platform, sdk, ignored))
      out += std::string("\t\t{ ") + destination.entry + " }\n";
  }

  if (catalyst)
    out += "\t\t{ platform:macOS, variant:Mac Catalyst, name:Any Mac }\n";

  out += "\n";
  return true;
}

bool runInfoOption(const Options &options, int &status) {
  if (options.xcodeVersion)
    status = printVersion(options);
  else if (options.showSDKs)
    status = showSDKs(options);
  else if (options.license)
    status = license(options);
  else
    return false;

  return true;
}

} // namespace program
