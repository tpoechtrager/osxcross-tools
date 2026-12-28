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


#include "build/settings.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "build/defaults.h"
#include "build/install.h"
#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "settings/xcconfig.h"
#include "common/crypto/md5.h"

namespace build {
namespace {

// The key of an assignment with its conditions in Xcode's order. Xcode sorts
// the settings of a project file by it, whatever their order in the file:
// without a condition first, then [arch=...], [config=...] alone, and so on.
std::string getSortKey(const settings::Assignment &assignment) {
  std::string key = assignment.name;

  for (const char *parameter : {"config", "sdk", "variant", "arch"}) {
    for (const settings::Condition &condition : assignment.conditions) {
      if (condition.parameter == parameter)
        key += "[" + condition.parameter + "=" + condition.pattern + "]";
    }
  }

  return key;
}

// The settings that the Swift packages of a target need, after those of the
// project, which keep their values.
void pushAddedSettings(const project::Target &target, settings::Table &table) {
  for (const auto &setting : target.addedSettings) {
    settings::Assignment assignment;

    if (!settings::parseKey(setting.first, /*xcconfig=*/false, assignment))
      continue;

    assignment.value = "$(inherited) " + settings::joinList(setting.second);
    assignment.origin = "of a Swift package";
    table.push(assignment);
  }
}

// Pushes the build settings of a configuration in project.pbxproj; arrays
// become lists.
void pushBuildSettings(const plist::Value &buildSettings,
                       settings::Table &table,
                       std::vector<std::string> &warnings) {
  std::map<std::string, settings::Assignment> sorted;

  for (size_t i = 0; i < buildSettings.size(); ++i) {
    settings::Assignment assignment;
    const plist::Value &value = buildSettings.values[i];

    if (!settings::parseKey(buildSettings.keys[i], /*xcconfig=*/false,
                            assignment)) {
      warnings.push_back("ignored the build setting '" +
                         buildSettings.keys[i] + "'");
      continue;
    }

    if (value.isArray()) {
      std::vector<std::string> items;

      for (const plist::Value &item : value.values)
        items.push_back(item.string);

      assignment.value = settings::joinList(items);
    } else {
      assignment.value = value.string;
    }

    assignment.origin = "in the project";
    sorted[getSortKey(assignment)] = assignment;
  }

  for (const auto &entry : sorted)
    table.push(entry.second);
}

// The path of the .xcconfig that a configuration is based on; empty if it
// has none.
std::string getXCConfigPath(const project::Project &project,
                            const project::BuildConfiguration &config,
                            std::vector<std::string> &warnings) {
  if (config.baseConfigurationReference.empty())
    return std::string();

  project::Location location;

  if (!project::locate(project, config.baseConfigurationReference,
                       location)) {
    warnings.push_back("cannot find the .xcconfig of the configuration " +
                       config.name);
    return std::string();
  }

  if (location.base.empty())
    return location.path;

  if (location.base != "SOURCE_ROOT" && location.base != "SRCROOT") {
    warnings.push_back("the .xcconfig of the configuration " + config.name +
                       " is relative to " + location.base +
                       ", which is not supported");
    return std::string();
  }

  return platform::getAbsolutePath(
      util::joinPath(project.sourceRoot(), location.path));
}

bool pushXCConfig(const std::string &path, const project::Project &project,
                  settings::Table &table, std::vector<std::string> &warnings,
                  std::string &error) {
  settings::XCConfig config;

  if (!settings::readXCConfig(path, project.sourceRoot(), config, error))
    return false;

  for (const settings::Assignment &assignment : config.assignments)
    table.push(assignment);

  warnings.insert(warnings.end(), config.warnings.begin(),
                  config.warnings.end());
  return true;
}

void pushVariables(const Request &request, settings::Table &table) {
  for (const auto &variable : request.environment)
    table.pushEnvironment(variable.first, variable.second);
}

// The levels below the defaults: the environment and what is built.
void pushEnvironment(const project::Project &project,
                     const project::Target &target,
                     const std::string &configuration,
                     const Request &request, settings::Table &table) {
  table.push("HOME", settings::escapeValue(request.home));
  table.push("USER", request.user);
  table.push("INSTALL_OWNER", "$(USER)");
  table.push("INSTALL_GROUP", request.group);
  table.push("ACTION", request.action);
  table.push("CONFIGURATION", configuration);
  table.push("PROJECT", settings::escapeValue(project.name));
  table.push("PROJECT_NAME", settings::escapeValue(project.name));
  table.push("PROJECT_DIR", settings::escapeValue(project.sourceDir));
  table.push("PROJECT_FILE_PATH", settings::escapeValue(project.path));
  table.push("SRCROOT", settings::escapeValue(project.sourceRoot()));
  table.push("SOURCE_ROOT", "$(SRCROOT)");
  table.push("LOCROOT", "$(SRCROOT)");
  table.push("LOCSYMROOT", "$(SRCROOT)");
  table.push("WORKSPACE_DIR",
             settings::escapeValue(request.workspaceDir.empty()
                                       ? project.path
                                       : request.workspaceDir));
  table.push("TARGET_NAME", target.name);
  table.push("TARGETNAME", "$(TARGET_NAME)");
  table.push("NATIVE_ARCH", request.nativeArch);
  table.push("COLOR_DIAGNOSTICS", request.colorDiagnostics ? "YES" : "NO");

  if (!target.productType.empty())
    table.push("PRODUCT_TYPE", target.productType);

  if (!project.developmentRegion.empty())
    table.push("DEVELOPMENT_LANGUAGE", project.developmentRegion);
}

// The layout of DerivedData, which replaces build/ and overrides what the
// project and its .xcconfig files set (measured with Xcode 27.3).
void pushDerivedData(const Request &request, settings::Table &table) {
  if (request.derivedDataPath.empty())
    return;

  const std::string path = settings::escapeValue(request.derivedDataPath);
  table.push("SYMROOT", path + "/Build/Products");
  table.push("OBJROOT", path + "/Build/Intermediates.noindex");
  table.push("SHARED_PRECOMPS_DIR", "$(OBJROOT)/PrecompiledHeaders");

  if (isInstallAction(request.action) && !request.scheme.empty())
    pushArchiveDerivedData(request.derivedDataPath, request.scheme, table);
}

// The levels from the project up to the command line.
bool pushProjectLevels(const project::Project &project,
                       const project::Target &target,
                       const std::string &configuration,
                       const Request &request, settings::Table &table,
                       std::vector<std::string> &warnings,
                       std::string &error) {
  const project::BuildConfiguration *projectConfig =
      project.findConfiguration(project.buildConfigurationList,
                                configuration);
  const project::BuildConfiguration *targetConfig =
      project.findConfiguration(target.buildConfigurationList,
                                configuration);

  if (!projectConfig || !targetConfig) {
    error = "The project '" + project.name +
            "' does not contain a configuration named '" + configuration +
            "'.";
    return false;
  }

  for (const project::BuildConfiguration *config :
       {projectConfig, targetConfig}) {
    const std::string xcconfig = getXCConfigPath(project, *config, warnings);

    if (!xcconfig.empty() &&
        !pushXCConfig(xcconfig, project, table, warnings, error))
      return false;

    pushBuildSettings(config->buildSettings, table, warnings);
  }

  pushDerivedData(request, table);

  for (const auto &entry : request.overrides) {
    settings::Assignment assignment;
    assignment.name = entry.first;
    assignment.value = entry.second;
    assignment.origin = "on the command line";
    table.push(assignment);
  }

  if (!request.xcconfig.empty() &&
      !pushXCConfig(request.xcconfig, project, table, warnings, error))
    return false;

  return true;
}

bool contains(const std::vector<std::string> &names, const std::string &name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

settings::ConditionValues getConditions(const std::string &configuration,
                                        const std::string &sdkName) {
  settings::ConditionValues values;
  values.set("config", configuration);

  if (!sdkName.empty())
    values.set("sdk", sdkName);

  return values;
}

// A test bundle with TEST_HOST is built into the PlugIns folder of that app
// and loads its frameworks.
void pushTestBundleSettings(settings::Table &table) {
  if (table.isYes("ENABLE_TESTING_SEARCH_PATHS") &&
      !table.get("PLATFORM_DIR").empty()) {
    table.push("SYSTEM_FRAMEWORK_SEARCH_PATHS",
               "$(inherited) $(PLATFORM_DIR)/Developer/Library/Frameworks");
    table.push("LIBRARY_SEARCH_PATHS",
               "$(inherited) $(PLATFORM_DIR)/Developer/usr/lib");
  }

  if (table.get("TEST_HOST").empty())
    return;

  // BUNDLE_EXECUTABLE_FOLDER_PATH is empty for a shallow bundle, which
  // leaves "//" in TEST_HOST.
  table.push("TEST_HOST", "$(inherited:standardizepath)");
  const std::string host = table.get("TEST_HOST");
  const size_t app = host.rfind(".app/");

  if (app == std::string::npos)
    return;

  const std::string wrapper = host.substr(0, app + 4);
  const bool deep = util::startsWith(host.substr(app + 5), "Contents/");
  table.push("LD_RUNPATH_SEARCH_PATHS",
             std::string("$(inherited) @executable_path/") +
                 (deep ? "../" : "") + "Frameworks");
  table.push("TARGET_BUILD_DIR",
             settings::escapeValue(wrapper +
                                   (deep ? "/Contents/PlugIns" : "/PlugIns")));
  table.push("DWARF_DSYM_FOLDER_PATH", "$(TARGET_BUILD_DIR)");
}

// The settings that others decide, whatever the project sets.
void pushDerivedSettings(settings::Table &table) {
  if (table.isYes("ENABLE_TESTABILITY")) {
    table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "NO");
    table.push("LD_EXPORT_GLOBAL_SYMBOLS", "YES");
    // Also over SWIFT_ENABLE_TESTABILITY = NO (measured with Xcode 27.3).
    table.push("SWIFT_ENABLE_TESTABILITY", "YES");
  }

  const std::string swiftVersion =
      getSwiftLanguageVersion(table.get("SWIFT_VERSION"));

  if (!swiftVersion.empty())
    table.push("EFFECTIVE_SWIFT_VERSION", swiftVersion);

  // Scripts read this one to skip work in builds for previews (measured with
  // Xcode 27.3, also over YES on the command line).
  if (table.isYes("ENABLE_PREVIEWS") &&
      (table.get("SWIFT_VERSION").empty() ||
       table.get("SWIFT_OPTIMIZATION_LEVEL") != "-Onone"))
    table.push("ENABLE_PREVIEWS", "NO");

  if (table.isYes("ENABLE_TESTABILITY") || table.isYes("MAKE_MERGEABLE"))
    table.push("STRIP_INSTALLED_PRODUCT", "NO");

  if (table.isYes("ENABLE_POINTER_AUTHENTICATION"))
    table.push("ARCHS_STANDARD", "$(inherited) arm64e");

  std::string sanitizers;

  if (table.isYes("ENABLE_ADDRESS_SANITIZER"))
    sanitizers += "-asan";

  if (table.isYes("ENABLE_THREAD_SANITIZER"))
    sanitizers += "-tsan";

  if (table.isYes("ENABLE_UNDEFINED_BEHAVIOR_SANITIZER"))
    sanitizers += "-ubsan";

  if (!sanitizers.empty())
    table.push("OBJECT_FILE_DIR_normal",
               "$(OBJECT_FILE_DIR)-normal" + sanitizers);

  if (table.get("PRODUCT_TYPE") == UnitTestProductType)
    pushTestBundleSettings(table);
}

// ARCHS keeps only the architectures that VALID_ARCHS lists and
// EXCLUDED_ARCHS does not. If none is left, ARCHS and ARCHS_BASE are not
// defined (-arch nope, or -arch x86_64 for an iOS device).
void filterArchs(settings::Table &table, std::string &warning) {
  if (!table.isDefined("VALID_ARCHS"))
    return;

  const std::vector<std::string> valid =
      settings::splitList(table.get("VALID_ARCHS"));
  const std::vector<std::string> excluded =
      settings::splitList(table.get("EXCLUDED_ARCHS"));
  const std::vector<std::string> archs =
      settings::splitList(table.get("ARCHS"));
  std::vector<std::string> kept;

  for (const std::string &arch : archs) {
    if (contains(valid, arch) && !contains(excluded, arch))
      kept.push_back(arch);
  }

  if (kept.empty()) {
    if (!archs.empty()) {
      std::string list;

      for (const std::string &arch : valid)
        list += (list.empty() ? "" : ", ") + arch;

      warning = "None of the architectures in ARCHS (" + table.get("ARCHS") +
                ") are valid. Consider setting ARCHS to $(ARCHS_STANDARD) or "
                "updating it to include at least one value from VALID_ARCHS (" +
                list + ").";
    }

    table.remove("ARCHS");
    table.remove("ARCHS_BASE");
  } else if (kept.size() != archs.size()) {
    table.push("ARCHS", settings::joinList(kept));
  }
}

// Keeps the active architecture of ARCHS, or the first one that an arm64 Mac
// can also run. If there is none, Xcode builds all of ARCHS.
void selectActiveArch(const std::string &nativeArch, settings::Table &table) {
  std::vector<std::string> candidates(1, nativeArch);

  if (nativeArch == "arm64") {
    candidates.push_back("arm64e");
    candidates.push_back("x86_64");
  }

  const std::vector<std::string> archs =
      settings::splitList(table.get("ARCHS"));

  for (const std::string &arch : candidates) {
    if (contains(archs, arch)) {
      table.push("ARCHS", arch);
      return;
    }
  }
}

// Xcode warns for a bundle whose TARGETED_DEVICE_FAMILY has neither 2
// (iPad) nor 6 (Mac); the Info.plist then gets 6.
void checkCatalystFamilies(const project::Project &project,
                           const project::Target &target,
                           const settings::Table &table,
                           std::vector<std::string> &warnings) {
  const std::string families = table.get("TARGETED_DEVICE_FAMILY");

  if (families.find('2') != std::string::npos ||
      families.find('6') != std::string::npos)
    return;

  warnings.push_back(
      std::string("TARGETED_DEVICE_FAMILY value ") +
      (families.empty() ? "" : "(" + families + ") ") +
      "does not contain any device family values compatible with the Mac "
      "Catalyst platform. Please add one or more of the following values to "
      "the TARGETED_DEVICE_FAMILY build setting to indicate the device "
      "families supported by this target: '2' (indicating 'iPad'), '6' "
      "(indicating 'Mac'). (in target '" +
      target.name + "' from project '" + project.name + "')");
}

// True if the settings or the .xcconfig of a configuration assign SYMROOT or
// OBJROOT without a condition. An .xcconfig that cannot be read does not
// count; the build reports it.
bool assignsBuildRoot(const project::Project &project,
                      const project::BuildConfiguration &config) {
  for (const std::string &key : config.buildSettings.keys) {
    if (key == "SYMROOT" || key == "OBJROOT")
      return true;
  }

  std::vector<std::string> warnings;
  const std::string path = getXCConfigPath(project, config, warnings);
  settings::XCConfig xcconfig;
  std::string error;

  if (path.empty() || !settings::readXCConfig(path, project.sourceRoot(),
                                              xcconfig, error))
    return false;

  for (const settings::Assignment &assignment : xcconfig.assignments) {
    if (assignment.conditions.empty() &&
        (assignment.name == "SYMROOT" || assignment.name == "OBJROOT"))
      return true;
  }

  return false;
}

} // unnamed namespace

bool setsBuildRoot(const project::Project &project) {
  for (const auto &list : project.configurationLists) {
    for (const std::string &id : list.second.configurations) {
      auto it = project.buildConfigurations.find(id);

      if (it != project.buildConfigurations.end() &&
          assignsBuildRoot(project, it->second))
        return true;
    }
  }

  return false;
}

std::string getConfiguration(const project::Project &project,
                             const Request &request) {
  if (!request.configuration.empty())
    return request.configuration;

  auto it = project.configurationLists.find(project.buildConfigurationList);

  if (it != project.configurationLists.end() &&
      !it->second.defaultConfigurationName.empty())
    return it->second.defaultConfigurationName;

  const std::vector<std::string> names = project.getConfigurationNames();
  return names.empty() ? std::string() : names[0];
}

std::string getDerivedDataName(const std::string &path) {
  const std::string digest = crypto::md5(path);
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(digest.data());
  std::string hash;

  // Each half of the digest, as a big-endian number, in 14 letters of base
  // 26 with the least significant one at the end.
  for (int half = 0; half < 2; ++half) {
    uint64_t number = util::readBE64(bytes + 8 * half);
    std::string letters(14, 'a');

    for (int i = 13; i >= 0; --i) {
      letters[i] = static_cast<char>('a' + number % 26);
      number /= 26;
    }

    hash += letters;
  }

  std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');

  if (dot != std::string::npos && dot > 0)
    name.erase(dot);

  return name + "-" + hash;
}

namespace {

// makeSettings() without request.macSDK and request.companionSDK.
bool makeOwnSettings(const project::Project &project,
                     const project::Target &target, const Request &request,
                     TargetSettings &result, std::string &error) {
  result = TargetSettings();
  result.configuration = getConfiguration(project, request);

  // SDKROOT can depend on the configuration but not on the SDK; the levels
  // without the SDK and the platform tell which SDK it is.
  settings::Table probe;
  pushVariables(request, probe);
  pushDefaults(probe);

  if (!pushProjectLevels(project, target, result.configuration, request,
                         probe, result.warnings, error))
    return false;

  probe.setConditionValues(getConditions(result.configuration, ""));
  std::string sdkName = probe.get("SDKROOT");

  if (sdkName.empty())
    sdkName = "macosx";

  std::string sdkError;
  result.haveSDK = sdk::findSDK(sdkName, result.sdk, sdkError);

  // Without SUPPORTS_MACCATALYST, the product type decides for the targets of
  // iOS, by the SDK that the command line gives them.
  const sdk::Platform *given =
      result.haveSDK ? result.sdk.platform
                     : sdk::findPlatform(sdk::getPlatformName(
                           util::getBaseName(sdkName)));
  const std::string givenName = given ? given->name : "";
  const bool variant = probe.get("SDK_VARIANT") == "iosmac";
  const bool supportsCatalyst =
      probe.isDefined("SUPPORTS_MACCATALYST")
          ? probe.isYes("SUPPORTS_MACCATALYST")
          : (variant || givenName == "iphoneos" ||
             givenName == "iphonesimulator") &&
                supportsCatalystByDefault(target.productType);
  const bool catalyst = (request.catalyst || variant) && supportsCatalyst;

  // Mac Catalyst builds with the macOS SDK, whatever SDKROOT names.
  if (catalyst && (!result.haveSDK ||
                   std::string(result.sdk.platform->name) != "macosx")) {
    sdkName = "macosx";
    result.haveSDK = sdk::findSDK(sdkName, result.sdk, sdkError);
  }

  if (!result.haveSDK)
    result.warnings.push_back(sdkError);

  if (catalyst && !(result.haveSDK && result.sdk.catalyst.available)) {
    error = "Mac Catalyst needs a macOS SDK with System/iOSSupport and the "
            "versions of iOSMac_macOS in SDKSettings; " +
            (result.haveSDK ? result.sdk.path + " lacks them" : sdkError);
    return false;
  }

  const sdk::Platform *platform =
      result.haveSDK ? result.sdk.platform
                     : sdk::findPlatform(sdk::getPlatformName(
                           util::getBaseName(sdkName)));

  if (!platform)
    platform = sdk::findPlatform("macosx");

  if (catalyst) {
    platform = &sdk::getCatalystPlatform();
  } else if (request.catalyst && std::string(platform->name) == "iphoneos") {
    result.warnings.push_back(
        "target '" + target.name + "' does not support Mac Catalyst "
        "(SUPPORTS_MACCATALYST is not YES) and is built for iOS, as Xcode "
        "does");
  }

  settings::Table &table = result.table;
  pushVariables(request, table);
  pushEnvironment(project, target, result.configuration, request, table);
  pushDefaults(table);
  std::string version = result.haveSDK ? result.sdk.version : std::string();

  if (catalyst)
    version = result.sdk.catalyst.defaultTarget;

  pushPlatformDefaults(*platform, version, table);
  const std::string projectInstallPath = probe.get("INSTALL_PATH");
  pushProductTypeDefaults(target.productType, *platform,
                          probe.isDefined("INSTALL_PATH")
                              ? &projectInstallPath
                              : nullptr,
                          table);
  table.markProjectLevels();

  std::vector<std::string> ignored;

  if (!pushProjectLevels(project, target, result.configuration, request,
                         table, ignored, error))
    return false;

  table.setConditionValues(getConditions(
      result.configuration,
      result.haveSDK ? result.sdk.canonicalName : sdkName));

  // An aggregate target has no product to search for headers in.
  if (!target.productType.empty())
    pushImplicitSettings(table);

  pushAddedSettings(target, table);

  if (result.haveSDK)
    pushSDKSettings(result.sdk, table);

  if (catalyst)
    pushCatalystSettings(result.sdk, table);

  pushDerivedSettings(table);
  pushInstallSettings(request.action, !target.productType.empty(), table);

  if (catalyst && table.isDefined("PRODUCT_BUNDLE_PACKAGE_TYPE"))
    checkCatalystFamilies(project, target, table, result.warnings);

  // A scheme of a device platform builds for any device of the platform,
  // like Xcode for "Any iOS Device", which has no active architecture.
  const bool runsHere = std::string(platform->name) == "macosx" ||
                        std::string(platform->tripleEnvironment) == "simulator";

  if (request.genericDestination)
    table.push("ONLY_ACTIVE_ARCH", "NO");

  filterArchs(table, result.archWarning);

  if (request.activeArchOnly && !request.archOption && runsHere &&
      table.isYes("ONLY_ACTIVE_ARCH"))
    selectActiveArch(request.nativeArch, table);

  return true;
}

} // unnamed namespace

bool supportsMacOS(const settings::Table &table) {
  const std::vector<std::string> platforms =
      settings::splitList(table.get("SUPPORTED_PLATFORMS"));
  return table.get("PLATFORM_NAME") == "macosx" ||
         std::find(platforms.begin(), platforms.end(), "macosx") !=
             platforms.end();
}

namespace {

// Whether the target is one of the system of request.companionSDK: its own
// SDKROOT is one of that system, and it cannot build for the SDKROOT of the
// destination, which is the last override.
bool isCompanion(const project::Project &project,
                 const project::Target &target, const Request &request) {
  std::string destination;
  Request own = request;
  own.overrides.clear();

  for (const auto &setting : request.overrides) {
    if (setting.first == "SDKROOT")
      destination = setting.second;
    else
      own.overrides.push_back(setting);
  }

  TargetSettings settings;
  std::string error;
  sdk::SDK found;

  if (!makeOwnSettings(project, target, own, settings, error) ||
      !sdk::findSDK(destination, found, error))
    return false;

  const std::vector<std::string> platforms =
      settings::splitList(settings.table.get("SUPPORTED_PLATFORMS"));
  const bool watch = util::startsWith(request.companionSDK, "watch");

  return util::startsWith(settings.table.get("PLATFORM_NAME"),
                          watch ? "watch" : "iphone") &&
         std::find(platforms.begin(), platforms.end(),
                   found.platform->name) == platforms.end();
}

} // unnamed namespace

bool makeSettings(const project::Project &project,
                  const project::Target &target, const Request &request,
                  TargetSettings &result, std::string &error) {
  if (!request.companionSDK.empty() && isCompanion(project, target, request)) {
    Request companion = request;
    companion.companionSDK.clear();
    companion.overrides.push_back(
        std::make_pair("SDKROOT", request.companionSDK));
    return makeOwnSettings(project, target, companion, result, error);
  }

  if (!makeOwnSettings(project, target, request, result, error))
    return false;

  if (request.macSDK.empty() || !supportsMacOS(result.table))
    return true;

  for (const auto &setting : request.overrides) {
    if (setting.first == "SDKROOT")
      return true;
  }

  Request own = request;
  own.overrides.push_back(std::make_pair("SDKROOT", request.macSDK));
  return makeOwnSettings(project, target, own, result, error);
}

void resolveBuildPaths(settings::Table &table) {
  const std::string root = table.get("SRCROOT");

  // In this order: the default of each refers to one before it.
  for (const char *name :
       {"SYMROOT", "OBJROOT", "DSTROOT", "CONFIGURATION_BUILD_DIR",
        "TARGET_BUILD_DIR", "TARGET_TEMP_DIR"}) {
    const std::string value = table.get(name);

    if (value.empty() || (value[0] == '/' &&
                          value.find("/..") == std::string::npos))
      continue;

    table.push(name, settings::escapeValue(
                         value[0] == '/' ? value
                                         : util::joinPath(root, value)));
    table.push(name, "$(inherited:standardizepath)");
  }
}

} // namespace build
