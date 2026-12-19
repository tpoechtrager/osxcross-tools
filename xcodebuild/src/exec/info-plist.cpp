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


#include "exec/info-plist.h"

#include <cstdlib>
#include <string>
#include <vector>

#include "common/base/util/file.h"

namespace exec {
namespace {

// The name of a platform in CFBundleSupportedPlatforms: the name of its
// folder in Xcode (MacOSX.platform). Measured for macosx and iphoneos.
std::string getBundlePlatformName(const std::string &platform) {
  static const struct {
    const char *platform;
    const char *name;
  } Names[] = {
      {"macosx", "MacOSX"},
      {"iphoneos", "iPhoneOS"},
      {"iphonesimulator", "iPhoneSimulator"},
      {"appletvos", "AppleTVOS"},
      {"appletvsimulator", "AppleTVSimulator"},
      {"watchos", "WatchOS"},
      {"watchsimulator", "WatchSimulator"},
      {"xros", "XROS"},
      {"xrsimulator", "XRSimulator"},
      {"driverkit", "DriverKit"},
  };

  for (const auto &entry : Names) {
    if (platform == entry.platform)
      return entry.name;
  }

  return platform;
}

bool hasKey(const plist::Value &dict, const char *key) {
  return dict[key].type != plist::Value::NONE;
}

void setIfDefined(plist::Value &dict, const char *key,
                  const settings::Table &table, const char *setting) {
  const std::string value = table.get(setting);

  if (!value.empty())
    dict.set(key, plist::makeString(value));
}

void setIfMissing(plist::Value &dict, const char *key,
                  const settings::Table &table, const char *setting) {
  if (!hasKey(dict, key))
    setIfDefined(dict, key, table, setting);
}

// Expands the build settings in every string of a value.
void expand(plist::Value &value, const settings::Table &table) {
  if (value.type == plist::Value::STRING) {
    value.string = table.expand(value.string);
    return;
  }

  for (plist::Value &member : value.values)
    expand(member, table);
}

} // unnamed namespace

void addInfoPlistKeys(plist::Value &dict, const settings::Table &table,
                      const std::string &platform,
                      const std::vector<std::string> &requiredArchs) {
  setIfDefined(dict, "BuildMachineOSBuild", table,
               "MAC_OS_X_PRODUCT_BUILD_VERSION");

  if (!hasKey(dict, "CFBundleSupportedPlatforms")) {
    plist::Value platforms = plist::makeArray();
    platforms.append(plist::makeString(getBundlePlatformName(platform)));
    dict.set("CFBundleSupportedPlatforms", platforms);
  }

  // A key of the source is kept: DTSDKName = mine stays (measured with
  // plist-cases); the other DT keys are taken to behave the same.
  setIfMissing(dict, "DTCompiler", table, "GCC_VERSION");
  setIfMissing(dict, "DTPlatformBuild", table,
               "PLATFORM_PRODUCT_BUILD_VERSION");

  if (!hasKey(dict, "DTPlatformName"))
    dict.set("DTPlatformName", plist::makeString(platform));

  setIfMissing(dict, "DTPlatformVersion", table, "SDK_VERSION");
  setIfMissing(dict, "DTSDKBuild", table, "SDK_PRODUCT_BUILD_VERSION");
  setIfMissing(dict, "DTSDKName", table, "SDK_NAME");
  setIfMissing(dict, "DTXcode", table, "XCODE_VERSION_ACTUAL");
  setIfMissing(dict, "DTXcodeBuild", table, "XCODE_PRODUCT_BUILD_VERSION");

  const std::string minimum =
      table.get(table.get("DEPLOYMENT_TARGET_SETTING_NAME"));

  // The deployment target replaces LSMinimumSystemVersion = 10.9 of the
  // source (measured with plist-cases).
  if (platform == "macosx") {
    if (!minimum.empty())
      dict.set("LSMinimumSystemVersion", plist::makeString(minimum));
    return;
  }

  if (!minimum.empty())
    dict.set("MinimumOSVersion", plist::makeString(minimum));

  const std::vector<std::string> families =
      settings::splitList(table.get("TARGETED_DEVICE_FAMILY"));

  if (!hasKey(dict, "UIDeviceFamily") && !families.empty()) {
    plist::Value list = plist::makeArray();

    for (const std::string &item : families) {
      size_t start = 0;

      while (start <= item.size()) {
        size_t end = item.find(',', start);

        if (end == std::string::npos)
          end = item.size();

        if (end > start)
          list.append(plist::makeInteger(
              strtoll(item.substr(start, end - start).c_str(), nullptr, 10)));

        start = end + 1;
      }
    }

    dict.set("UIDeviceFamily", list);
  }

  if (!hasKey(dict, "UIRequiredDeviceCapabilities") &&
      !requiredArchs.empty()) {
    plist::Value list = plist::makeArray();

    for (const std::string &arch : requiredArchs)
      list.append(plist::makeString(arch));

    dict.set("UIRequiredDeviceCapabilities", list);
  }
}

void addGeneratedInfoPlistKeys(plist::Value &dict,
                               const settings::Table &table,
                               const std::string &productType) {
  static const struct {
    const char *key;
    const char *setting;
  } Keys[] = {
      {"CFBundleDevelopmentRegion", "DEVELOPMENT_LANGUAGE"},
      {"CFBundleExecutable", "EXECUTABLE_NAME"},
      {"CFBundleIdentifier", "PRODUCT_BUNDLE_IDENTIFIER"},
      {"CFBundleName", "PRODUCT_NAME"},
      {"CFBundleShortVersionString", "MARKETING_VERSION"},
      {"CFBundleVersion", "CURRENT_PROJECT_VERSION"},
  };
  static const struct {
    const char *productType;
    const char *packageType;
  } PackageTypes[] = {
      {"com.apple.product-type.application", "APPL"},
      {"com.apple.product-type.bundle", "BNDL"},
      {"com.apple.product-type.framework", "FMWK"},
  };

  // The settings replace the keys of a source Info.plist; without
  // MARKETING_VERSION and CURRENT_PROJECT_VERSION, its versions are
  // removed (measured with ios-app, whose Info.plist has both versions).
  // Other empty settings keep the key of the source.
  for (const auto &entry : Keys) {
    const std::string setting = entry.setting;

    if (!table.get(setting).empty())
      setIfDefined(dict, entry.key, table, entry.setting);
    else if (setting == "MARKETING_VERSION" ||
             setting == "CURRENT_PROJECT_VERSION")
      dict.remove(entry.key);
  }

  if (!hasKey(dict, "CFBundleInfoDictionaryVersion"))
    dict.set("CFBundleInfoDictionaryVersion", plist::makeString("6.0"));

  for (const auto &entry : PackageTypes) {
    if (productType == entry.productType &&
        !hasKey(dict, "CFBundlePackageType"))
      dict.set("CFBundlePackageType", plist::makeString(entry.packageType));
  }

  const std::string prefix = "INFOPLIST_KEY_";
  const std::string iPad = "_iPad";

  for (const std::string &name : table.getNames()) {
    if (name.compare(0, prefix.size(), prefix) != 0 ||
        name.size() == prefix.size())
      continue;

    std::string key = name.substr(prefix.size());
    const std::string value = table.get(name);

    // Measured with ios-app: UILaunchScreen_Generation = YES gives the
    // dictionary UILaunchScreen = {UILaunchScreen = {}}, the suffix _iPad
    // becomes ~ipad, and the orientations are a list.
    if (key == "UILaunchScreen_Generation") {
      if (value != "YES")
        continue;

      plist::Value screen = plist::makeDict();
      screen.set("UILaunchScreen", plist::makeDict());
      dict.set("UILaunchScreen", screen);
      continue;
    }

    if (key.size() > iPad.size() &&
        key.compare(key.size() - iPad.size(), iPad.size(), iPad) == 0)
      key = key.substr(0, key.size() - iPad.size()) + "~ipad";

    if (value.empty())
      continue;

    if (key.compare(0, 32, "UISupportedInterfaceOrientations") == 0) {
      plist::Value list = plist::makeArray();

      for (const std::string &item : settings::splitList(value))
        list.append(plist::makeString(item));

      dict.set(key, list);
    } else if (value == "YES" || value == "NO") {
      dict.set(key, plist::makeBoolean(value == "YES"));
    } else {
      dict.set(key, plist::makeString(value));
    }
  }

  // Measured for an app on iphoneos and iphonesimulator.
  const std::string platform = table.get("PLATFORM_NAME");

  if (productType == "com.apple.product-type.application" &&
      (platform == "iphoneos" || platform == "iphonesimulator") &&
      !hasKey(dict, "LSRequiresIPhoneOS"))
    dict.set("LSRequiresIPhoneOS", plist::makeBoolean(true));
}

bool processInfoPlist(const std::vector<std::string> &args,
                      const settings::Table &table, std::string &error) {
  std::string source;
  std::string output;
  std::string pkgInfo;
  std::string format;
  std::string platform;
  std::string productType;
  std::vector<std::string> requiredArchs;
  bool expandSettings = false;

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];
    const bool hasValue = i + 1 < args.size();

    if (arg == "-expandbuildsettings") {
      expandSettings = true;
    } else if (arg == "-o" && hasValue) {
      output = args[++i];
    } else if (arg == "-genpkginfo" && hasValue) {
      pkgInfo = args[++i];
    } else if (arg == "-format" && hasValue) {
      format = args[++i];
    } else if (arg == "-platform" && hasValue) {
      platform = args[++i];
    } else if (arg == "-requiredArchitecture" && hasValue) {
      requiredArchs.push_back(args[++i]);
    } else if (arg == "-producttype" && hasValue) {
      productType = args[++i];
    } else if (arg == "-scanforprivacyfile" && hasValue) {
      ++i;
    } else if (!arg.empty() && arg[0] != '-' && source.empty()) {
      source = arg;
    } else {
      error = "builtin-infoPlistUtility: unknown argument '" + arg + "'";
      return false;
    }
  }

  util::Bytes data;
  plist::Value dict;

  if (source.empty() || output.empty()) {
    error = "builtin-infoPlistUtility: the source or -o is missing";
    return false;
  }

  if (!util::readFile(source, data)) {
    error = "unable to read input file '" + source + "'";
    return false;
  }

  const std::string text = util::toString(data);

  if (!plist::parse(text, dict) || !dict.isDict()) {
    error = "unable to read the property list '" + source + "'";
    return false;
  }

  if (expandSettings)
    expand(dict, table);

  if (table.get("GENERATE_INFOPLIST_FILE") == "YES")
    addGeneratedInfoPlistKeys(dict, table, productType);

  addInfoPlistKeys(dict, table, platform, requiredArchs);

  const bool binary = format == "binary" ||
                      (format.empty() && text.compare(0, 6, "bplist") == 0);

  if (!util::writeFile(output, util::toBytes(binary ? plist::writeBinary(dict)
                                                    : plist::writeXML(dict)))) {
    error = "unable to write '" + output + "'";
    return false;
  }

  if (pkgInfo.empty())
    return true;

  const std::string type = dict["CFBundlePackageType"].string;
  const std::string signature = dict["CFBundleSignature"].string;
  const std::string content = (type.size() == 4 ? type : "APPL") +
                              (signature.size() == 4 ? signature : "????");

  if (!util::writeFile(pkgInfo, util::toBytes(content))) {
    error = "unable to write '" + pkgInfo + "'";
    return false;
  }

  return true;
}

} // namespace exec
