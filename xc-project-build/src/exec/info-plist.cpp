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


#include "build/defaults.h"
#include "exec/info-plist.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "common/base/plist/openstep.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "sdk/sdk.h"
#include "settings/plist.h"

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

// A type or creator code in PkgInfo.
std::string getFourCharacters(const plist::Value &value) {
  return value.isString() && value.string.size() == 4 ? value.string : "????";
}

// The INFOPLIST_KEY_ settings that Xcode knows; it ignores others. The
// types were measured with every name in Xcode 26.6.
enum KeyType {
  TEXT,
  FLAG,
  LIST,
};

const struct {
  const char *name;
  KeyType type;
} SettingKeys[] = {
    {"CFBundleDisplayName", TEXT},
    {"CLKComplicationPrincipalClass", TEXT},
    {"GCSupportsControllerUserInteraction", FLAG},
    {"GCSupportsGameMode", FLAG},
    {"ITSAppUsesNonExemptEncryption", FLAG},
    {"ITSEncryptionExportComplianceCode", TEXT},
    {"LSApplicationCategoryType", TEXT},
    {"LSBackgroundOnly", FLAG},
    {"LSSupportsOpeningDocumentsInPlace", FLAG},
    {"LSUIElement", FLAG},
    {"MetalCaptureEnabled", FLAG},
    {"NFCReaderUsageDescription", TEXT},
    {"NSAccessoryTrackingUsageDescription", TEXT},
    {"NSAppDataUsageDescription", TEXT},
    {"NSAppleEventsUsageDescription", TEXT},
    {"NSAppleMusicUsageDescription", TEXT},
    {"NSBluetoothAlwaysUsageDescription", TEXT},
    {"NSBluetoothPeripheralUsageDescription", TEXT},
    {"NSBluetoothWhileInUseUsageDescription", TEXT},
    {"NSCalendarsFullAccessUsageDescription", TEXT},
    {"NSCalendarsUsageDescription", TEXT},
    {"NSCalendarsWriteOnlyAccessUsageDescription", TEXT},
    {"NSCameraUsageDescription", TEXT},
    {"NSContactsUsageDescription", TEXT},
    {"NSCriticalMessagingUsageDescription", TEXT},
    {"NSDesktopFolderUsageDescription", TEXT},
    {"NSDocumentsFolderUsageDescription", TEXT},
    {"NSDownloadsFolderUsageDescription", TEXT},
    {"NSFaceIDUsageDescription", TEXT},
    {"NSFallDetectionUsageDescription", TEXT},
    {"NSFileProviderDomainUsageDescription", TEXT},
    {"NSFileProviderPresenceUsageDescription", TEXT},
    {"NSFinancialDataUsageDescription", TEXT},
    {"NSFocusStatusUsageDescription", TEXT},
    {"NSGKFriendListUsageDescription", TEXT},
    {"NSHandsTrackingUsageDescription", TEXT},
    {"NSHealthClinicalHealthRecordsShareUsageDescription", TEXT},
    {"NSHealthShareUsageDescription", TEXT},
    {"NSHealthUpdateUsageDescription", TEXT},
    {"NSHomeKitUsageDescription", TEXT},
    {"NSHumanReadableCopyright", TEXT},
    {"NSIdentityUsageDescription", TEXT},
    {"NSLocalNetworkUsageDescription", TEXT},
    {"NSLocationAlwaysAndWhenInUseUsageDescription", TEXT},
    {"NSLocationAlwaysUsageDescription", TEXT},
    {"NSLocationUsageDescription", TEXT},
    {"NSLocationWhenInUseUsageDescription", TEXT},
    {"NSMainNibFile", TEXT},
    {"NSMainStoryboardFile", TEXT},
    {"NSMicrophoneUsageDescription", TEXT},
    {"NSMotionUsageDescription", TEXT},
    {"NSNearbyInteractionAllowOnceUsageDescription", TEXT},
    {"NSNearbyInteractionUsageDescription", TEXT},
    {"NSNetworkVolumesUsageDescription", TEXT},
    {"NSPhotoLibraryAddUsageDescription", TEXT},
    {"NSPhotoLibraryUsageDescription", TEXT},
    {"NSPrincipalClass", TEXT},
    {"NSRemindersFullAccessUsageDescription", TEXT},
    {"NSRemindersUsageDescription", TEXT},
    {"NSRemovableVolumesUsageDescription", TEXT},
    {"NSSensorKitPrivacyPolicyURL", TEXT},
    {"NSSensorKitUsageDescription", TEXT},
    {"NSSiriUsageDescription", TEXT},
    {"NSSpeechRecognitionUsageDescription", TEXT},
    {"NSStickerSharingLevel", TEXT},
    {"NSSupportsLiveActivities", FLAG},
    {"NSSupportsLiveActivitiesFrequentUpdates", FLAG},
    {"NSSystemAdministrationUsageDescription", TEXT},
    {"NSSystemExtensionUsageDescription", TEXT},
    {"NSUserTrackingUsageDescription", TEXT},
    {"NSVideoSubscriberAccountUsageDescription", TEXT},
    {"NSVoIPUsageDescription", TEXT},
    {"NSWorldSensingUsageDescription", TEXT},
    {"OSBundleUsageDescription", TEXT},
    {"UIApplicationSupportsIndirectInputEvents", FLAG},
    {"UILaunchStoryboardName", TEXT},
    {"UIMainStoryboardFile", TEXT},
    {"UIRequiredDeviceCapabilities", LIST},
    {"UIRequiresFullScreen", FLAG},
    {"UIStatusBarHidden", FLAG},
    {"UIStatusBarStyle", TEXT},
    {"UISupportedInterfaceOrientations", LIST},
    {"UISupportedInterfaceOrientations_iPad", LIST},
    {"UISupportedInterfaceOrientations_iPhone", LIST},
    {"UISupportsDocumentBrowser", FLAG},
    {"UIUserInterfaceStyle", TEXT},
    {"WKApplication", FLAG},
    {"WKCompanionAppBundleIdentifier", TEXT},
    {"WKExtensionDelegateClassName", TEXT},
    {"WKRunsIndependentlyOfCompanionApp", FLAG},
    {"WKSupportsLiveActivityLaunchAttributeTypes", LIST},
    {"WKWatchOnly", FLAG},
};

// Removes keys that make no sense without a value or on the platform.
void removeKeys(plist::Value &dict, const std::string &platform) {
  for (const char *key :
       {"CFBundleDevelopmentRegion", "CFBundleExecutable",
        "CFBundleGetInfoString", "CFBundleIconFile", "CFBundleIdentifier",
        "CFBundleName", "CFBundlePackageType", "CFBundleShortVersionString",
        "CFBundleSignature", "CFBundleVersion", "NSHumanReadableCopyright",
        "NSMainNibFile", "NSPrincipalClass", "NSStickerSharingLevel"}) {
    if (dict[key].isString() && dict[key].string.empty())
      dict.remove(key);
  }

  if (platform == "macosx") {
    dict.remove("LSRequiresIPhoneOS");
    return;
  }

  for (const char *key : {"LSBackgroundOnly", "LSUIElement", "NSServices",
                          "NSSupportsAutomaticTermination",
                          "NSSupportsSuddenTermination"})
    dict.remove(key);
}

// True for numbers that dots separate. No number is fine as well.
bool isVersion(const std::string &version) {
  for (char c : version) {
    if (c != '.' && (c < '0' || c > '9'))
      return false;
  }

  return true;
}

const char *getTypeName(const plist::Value &value) {
  switch (value.type) {
  case plist::Value::ARRAY:
    return "array";
  case plist::Value::DICT:
    return "dictionary";
  case plist::Value::STRING:
    return "string";
  case plist::Value::BOOLEAN:
    return "boolean";
  case plist::Value::INTEGER:
    return "integer";
  case plist::Value::REAL:
    return "real";
  default:
    return "other";
  }
}

// Adds a key that comes from the settings. As in Xcode, a simple value
// replaces another one, a list adds the items that the source does not
// have, and the keys of a dictionary are added. Other types do not fit
// together.
bool mergeKey(plist::Value &dict, const std::string &key,
              const plist::Value &value, std::string &error) {
  const plist::Value old = dict[key.c_str()];
  const bool simple = !value.isArray() && !value.isDict();

  if (old.type == plist::Value::NONE ||
      (simple && !old.isArray() && !old.isDict())) {
    dict.set(key, value);
    return true;
  }

  plist::Value merged = old;

  if (value.isArray() && old.isArray()) {
    for (const plist::Value &item : value.values) {
      bool known = false;

      for (const plist::Value &oldItem : old.values)
        known = known || (oldItem.isString() && oldItem.string == item.string);

      if (!known)
        merged.append(item);
    }
  } else if (value.isArray() && old.isDict() &&
             key == "UIRequiredDeviceCapabilities") {
    for (const plist::Value &item : value.values)
      merged.set(item.string, plist::makeBoolean(true));
  } else if (value.isDict() && old.isDict()) {
    for (size_t i = 0; i < value.size(); ++i)
      merged.set(value.keys[i], value.values[i]);
  } else {
    error = std::string("tried to merge ") + getTypeName(value) +
            " value for key '" + key + "' onto " + getTypeName(old) +
            " value";
    return false;
  }

  dict.set(key, merged);
  return true;
}

bool addKeysOfSettings(plist::Value &dict, const settings::Table &table,
                       std::string &error) {
  const std::string prefix = "INFOPLIST_KEY_";

  for (const auto &entry : SettingKeys) {
    const std::string setting = prefix + entry.name;

    if (!table.isDefined(setting))
      continue;

    const std::string value = table.get(setting);
    std::string key = entry.name;
    const size_t device = key.find("_iP");

    // UISupportedInterfaceOrientations_iPad: ~ipad in the file.
    if (device != std::string::npos)
      key = key.substr(0, device) +
            (key.compare(device, 5, "_iPad") == 0 ? "~ipad" : "~iphone");

    plist::Value added = plist::makeString(value);

    if (entry.type == LIST) {
      added = plist::makeArray();

      for (const std::string &item : settings::splitList(value))
        added.append(plist::makeString(item));
    } else if (entry.type == FLAG) {
      added = plist::makeBoolean(settings::isYes(value));
    }

    if (!mergeKey(dict, key, added, error))
      return false;
  }

  if (table.isYes(prefix + "UILaunchScreen_Generation")) {
    plist::Value screen = plist::makeDict();
    screen.set("UILaunchScreen", plist::makeDict());

    if (!mergeKey(dict, "UILaunchScreen", screen, error))
      return false;
  }

  if (table.isYes(prefix + "UIApplicationSceneManifest_Generation")) {
    plist::Value manifest = plist::makeDict();
    manifest.set("UIApplicationSupportsMultipleScenes",
                 plist::makeBoolean(true));
    manifest.set("UISceneConfigurations", plist::makeDict());

    if (!mergeKey(dict, "UIApplicationSceneManifest", manifest, error))
      return false;
  }

  return true;
}

// The architectures of the target replace those of the source. Xcode does
// not know the names of older ones and keeps them.
void addRequiredArchs(plist::Value &dict,
                      const std::vector<std::string> &requiredArchs) {
  const char *const key = "UIRequiredDeviceCapabilities";
  const plist::Value old = dict[key];
  plist::Value capabilities = old.isDict() ? plist::makeDict()
                                           : plist::makeArray();
  std::vector<std::string> found;

  for (size_t i = 0; i < old.size(); ++i) {
    const std::string name = old.isDict() ? old.keys[i] : old.values[i].string;

    if (std::find(requiredArchs.begin(), requiredArchs.end(), name) !=
        requiredArchs.end())
      found.push_back(name);
    else if (name == "armv7" || name == "armv7s" || name == "arm64" ||
             name == "arm64e" || name == "x86_64")
      continue;

    if (old.isDict())
      capabilities.set(name, old.values[i]);
    else
      capabilities.append(old.values[i]);
  }

  for (size_t i = requiredArchs.size(); i-- > 0;) {
    const std::string &arch = requiredArchs[i];

    if (capabilities.isDict())
      capabilities.set(arch, plist::makeBoolean(true));
    else if (std::find(found.begin(), found.end(), arch) == found.end())
      capabilities.values.insert(capabilities.values.begin(),
                                 plist::makeString(arch));
  }

  dict.set(key, capabilities);
}

// The device families in TARGETED_DEVICE_FAMILY that the platform has, or
// all of the platform if there are none. Xcode ignores others, such as 6 of
// Mac Catalyst.
plist::Value getDeviceFamilies(const std::string &setting,
                               const std::string &platform) {
  std::string known = "1,2";

  if (util::startsWith(platform, "appletv"))
    known = "3";
  else if (util::startsWith(platform, "watch"))
    known = "4";
  else if (util::startsWith(platform, "xr"))
    known = "7";

  plist::Value list = plist::makeArray();

  for (const std::string &text : {setting, known}) {
    long long family = 0;

    for (char c : text + ",") {
      if (c >= '0' && c <= '9') {
        family = std::min(family * 10 + (c - '0'), 1000LL);
        continue;
      }

      if (family > 0 && family < 10 &&
          known.find(static_cast<char>('0' + family)) != std::string::npos)
        list.append(plist::makeInteger(family));

      family = 0;
    }

    if (list.size() > 0)
      break;
  }

  return list;
}

// Mac Catalyst has the iPad idiom (2) and the Mac idiom (6). An application
// gets one of them, the Mac idiom if TARGETED_DEVICE_FAMILY has it;
// frameworks and bundles get what it has. Without either, Xcode takes 6.
void addCatalystKeys(plist::Value &dict, const settings::Table &table) {
  // The families are numbers below 10, separated by commas.
  const std::string families = table.get("TARGETED_DEVICE_FAMILY");
  const bool pad = families.find('2') != std::string::npos;
  const bool mac = families.find('6') != std::string::npos;

  const bool application =
      table.get("PRODUCT_BUNDLE_PACKAGE_TYPE") == "APPL";
  plist::Value list = plist::makeArray();

  if (pad && !(application && mac))
    list.append(plist::makeInteger(2));

  if (mac || !pad)
    list.append(plist::makeInteger(6));

  dict.set("UIDeviceFamily", list);

  if (!application)
    return;

  for (const char *key :
       {"NSSupportsAutomaticTermination", "NSSupportsSuddenTermination"}) {
    if (!hasKey(dict, key))
      dict.set(key, plist::makeBoolean(true));
  }
}

// A partial Info.plist file.
bool readDictionary(const std::string &file, plist::Value &dict,
                    std::string &error) {
  util::Bytes content;

  if (util::readFile(file, content) &&
      plist::parse(util::toString(content), dict) && dict.isDict())
    return true;

  error = "unable to read the property list '" + file + "'";
  return false;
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

  // Xcode removes only these two if the source sets them to "".
  for (const char *key : {"DTXcode", "DTXcodeBuild"}) {
    if (dict[key].isString() && dict[key].string.empty())
      dict.remove(key);
  }

  // Mac Catalyst has an iOS deployment target; the Info.plist has the macOS
  // version that follows from it.
  const std::string minimum =
      table.get(platform == "macosx"
                    ? std::string("MACOSX_DEPLOYMENT_TARGET")
                    : table.get("DEPLOYMENT_TARGET_SETTING_NAME"));

  // The deployment target replaces an older LSMinimumSystemVersion of the
  // source, but not a newer one.
  if (platform == "macosx") {
    if (!minimum.empty() && !dict["LSMinimumSystemVersion"].isArray() &&
        !sdk::isVersionAtLeast(dict["LSMinimumSystemVersion"].string, minimum))
      dict.set("LSMinimumSystemVersion", plist::makeString(minimum));

    if (table.isYes("IS_MACCATALYST"))
      addCatalystKeys(dict, table);

    return;
  }

  if (!minimum.empty() &&
      !sdk::isVersionAtLeast(dict["MinimumOSVersion"].string, minimum))
    dict.set("MinimumOSVersion", plist::makeString(minimum));

  // Also in Info.plist of Xcode 27.3 for watch apps, whatever the deployment
  // target is.
  if (util::startsWith(platform, "watch") &&
      table.get("PRODUCT_TYPE") == "com.apple.product-type.application" &&
      !hasKey(dict, "MinimumOSVersion~ipad"))
    dict.set("MinimumOSVersion~ipad", plist::makeString("9.0"));

  if (table.isYes("INFOPLIST_ENFORCE_MINIMUM_OS") &&
      dict["CFBundlePackageType"].string == "APPL" &&
      !hasKey(dict, "LSMinimumSystemVersion") && !minimum.empty())
    dict.set("LSMinimumSystemVersion", plist::makeString(minimum));

  // The setting replaces the families of the source.
  const std::string families = table.get("TARGETED_DEVICE_FAMILY");

  if (!families.empty())
    dict.set("UIDeviceFamily", getDeviceFamilies(families, platform));

  if (!requiredArchs.empty())
    addRequiredArchs(dict, requiredArchs);
}

bool addGeneratedInfoPlistKeys(plist::Value &dict,
                               const settings::Table &table,
                               const std::string &productType,
                               std::string &error) {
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
  // The settings replace the keys of a source Info.plist; without
  // MARKETING_VERSION and CURRENT_PROJECT_VERSION, its versions are
  // removed (measured with ios-app, whose Info.plist has both versions),
  // and without PRODUCT_BUNDLE_IDENTIFIER, its identifier.
  // Other empty settings keep the key of the source.
  for (const auto &entry : Keys) {
    const std::string setting = entry.setting;

    const std::string value = table.get(setting);

    if (value.empty()) {
      if (setting == "MARKETING_VERSION" ||
          setting == "CURRENT_PROJECT_VERSION" ||
          setting == "PRODUCT_BUNDLE_IDENTIFIER")
        dict.remove(entry.key);
    } else if (!mergeKey(dict, entry.key, plist::makeString(value), error)) {
      return false;
    }
  }

  const std::string packageType = table.get("PRODUCT_BUNDLE_PACKAGE_TYPE");

  if (!mergeKey(dict, "CFBundleInfoDictionaryVersion",
                plist::makeString("6.0"), error) ||
      (!packageType.empty() &&
       !mergeKey(dict, "CFBundlePackageType", plist::makeString(packageType),
                 error)) ||
      !addKeysOfSettings(dict, table, error))
    return false;

  static const char *const NoKeys[2] = {nullptr, nullptr};
  // Measured for an app on iphoneos and iphonesimulator.
  const std::string platform = table.get("PLATFORM_NAME");

  const build::ProductExtras *extras = build::getProductExtras(productType);

  for (const char *key : extras ? extras->infoKeys : NoKeys) {
    if (key && !mergeKey(dict, key, plist::makeBoolean(true), error))
      return false;
  }

  if (build::isApplication(productType) &&
      (platform == "iphoneos" || platform == "iphonesimulator"))
    return mergeKey(dict, "LSRequiresIPhoneOS", plist::makeBoolean(true),
                    error);

  return true;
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
  std::vector<std::string> additionalFiles;
  // The partial files of compiled interface files.
  std::vector<std::string> interfaceFiles;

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
    } else if (arg == "-additionalcontentfile" && hasValue) {
      additionalFiles.push_back(args[++i]);
    } else if (arg == "-interfacecontentfile" && hasValue) {
      interfaceFiles.push_back(args[++i]);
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

  if ((!plist::parse(text, dict) &&
       !plist::parseOpenStep(text, dict, error)) ||
      !dict.isDict()) {
    error = "unable to read the property list '" + source + "'";
    return false;
  }

  if (expandSettings)
    settings::expandPropertyList(dict, table, /*expandKeys=*/false);

  if (table.isYes("GENERATE_INFOPLIST_FILE") &&
      !addGeneratedInfoPlistKeys(dict, table, productType, error))
    return false;

  const plist::Value &capabilities = dict["UIRequiredDeviceCapabilities"];

  if (capabilities.type != plist::Value::NONE && !capabilities.isArray() &&
      !capabilities.isDict()) {
    error = std::string("'UIRequiredDeviceCapabilities' must be an array or "
                        "dictionary but it is a ") +
            getTypeName(capabilities) + " (file " + source + ")";
    return false;
  }

  const std::string minimum = dict["LSMinimumSystemVersion"].string;

  if (platform == "macosx" && !isVersion(minimum)) {
    error = "LSMinimumSystemVersion '" + minimum + "' is not a valid version.";
    return false;
  }

  removeKeys(dict, platform);
  addInfoPlistKeys(dict, table, platform, requiredArchs);

  // Such as the keys of the app icon, which replace those of the source
  // (measured with Xcode 27.3).
  for (const std::string &file : additionalFiles) {
    plist::Value more;

    if (!readDictionary(file, more, error))
      return false;

    for (size_t i = 0; i < more.size(); ++i)
      dict.set(more.keys[i], more.values[i]);
  }

  // How Xcode merges two values of a key from ibtool is not measured, so that
  // only equal values are taken.
  for (const std::string &file : interfaceFiles) {
    plist::Value more;

    if (!readDictionary(file, more, error))
      return false;

    for (size_t i = 0; i < more.size(); ++i) {
      const plist::Value &present = dict[more.keys[i].c_str()];

      if (present.type == plist::Value::NONE) {
        dict.set(more.keys[i], more.values[i]);
      } else if (plist::writeXML(present) != plist::writeXML(more.values[i])) {
        error = "'" + more.keys[i] + "' of '" + file + "' differs from the "
                "value in the Info.plist or from that of another interface "
                "file";
        return false;
      }
    }
  }

  const bool binary = format == "binary" ||
                      (format.empty() && text.compare(0, 6, "bplist") == 0);

  if (!util::writeFile(output, util::toBytes(binary ? plist::writeBinary(dict)
                                                    : plist::writeXML(dict)))) {
    error = "unable to write '" + output + "'";
    return false;
  }

  if (pkgInfo.empty())
    return true;

  const std::string content = getFourCharacters(dict["CFBundlePackageType"]) +
                              getFourCharacters(dict["CFBundleSignature"]);

  if (!util::writeFile(pkgInfo, util::toBytes(content))) {
    error = "unable to write '" + pkgInfo + "'";
    return false;
  }

  return true;
}

} // namespace exec
