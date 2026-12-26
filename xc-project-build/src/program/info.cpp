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

#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "build/defaults.h"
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

} // unnamed namespace

bool runInfoOption(const Options &options, int &status) {
  if (options.xcodeVersion)
    status = printVersion(options);
  else
    return false;

  return true;
}

} // namespace program
