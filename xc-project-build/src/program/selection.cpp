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


#include "program/selection.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

#ifndef _WIN32
#include <grp.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

#include "build/install.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "project/workspace.h"
#include "sdk/sdk.h"
#include "settings/table.h"

#ifndef _WIN32
// unistd.h declares it on some systems only.
extern char **environ;
#endif

namespace program {
namespace {

const project::Target *findTargetByID(const project::Project &project,
                                      const std::string &id) {
  auto it = project.targetObjects.find(id);
  return it == project.targetObjects.end() ? nullptr : &it->second;
}

// The target that a buildable reference of a scheme names: in the project
// of its container, by ID, else by name.
bool resolveBuildable(const project::Container &container,
                      const project::Scheme &scheme,
                      const project::BuildableReference &buildable,
                      SelectedTarget &selected) {
  const std::string containerDir = util::getDirName(scheme.containerPath);
  const std::string path = project::resolveLocation(
      buildable.referencedContainer, containerDir, containerDir);

  for (const project::Project &project : container.projects) {
    if (util::getRealPath(project.path) != util::getRealPath(path))
      continue;

    const project::Target *target =
        findTargetByID(project, buildable.blueprintIdentifier);

    if (!target)
      target = project.findTarget(buildable.blueprintName);

    if (target) {
      selected.project = &project;
      selected.target = target;
      return true;
    }
  }

  return false;
}

// Adds the targets of the test plans that the build entries do not name.
// False if the plans have none.
bool addTestTargets(const project::Container &container,
                    Selection &selection) {
  bool any = false;

  for (const TestPlan &plan : selection.testPlans) {
    for (const project::Testable &testable : plan.targets) {
      SelectedTarget selected;

      if (!resolveBuildable(container, *selection.scheme, testable, selected))
        continue;

      any = true;

      if (std::none_of(selection.targets.begin(), selection.targets.end(),
                       [&selected](const SelectedTarget &other) {
                         return other.target == selected.target;
                       }))
        selection.targets.push_back(selected);
    }
  }

  return any;
}

// Falls back to the default configuration of the project if it does not
// have the requested one. With a scheme, Apple's xcodebuild does not warn
// and also takes the default of the project, not that of the scheme
// (measured with -configuration nope).
void checkConfiguration(const project::Project &project, bool warn,
                        Selection &selection) {
  const std::string &name = selection.request.configuration;

  if (name.empty() ||
      project.findConfiguration(project.buildConfigurationList, name))
    return;

  if (warn)
    selection.warnings.push_back("--- xcodebuild: WARNING: Configuration " +
                                 name + " is not in the project. Building "
                                 "default configuration.");

  selection.request.configuration.clear();
}

// The settings of a selected target for a request; false if they cannot be
// made, such as for an .xcconfig file that cannot be read.
bool getSettings(const SelectedTarget &selected, const build::Request &request,
                 build::TargetSettings &settings, std::string &error) {
  return build::makeSettings(*selected.project, *selected.target, request,
                             settings, error);
}

// How a Mac can build a target without being asked for a platform: natively
// for macOS, or for Mac Catalyst if it is for iOS only and supports that.
struct MacSupport {
  bool native;
  bool catalyst;
};

MacSupport getMacSupport(const SelectedTarget &selected,
                         const build::Request &request) {
  MacSupport support = {false, false};
  build::TargetSettings settings;
  std::string error;

  if (!getSettings(selected, request, settings, error))
    return support;

  const std::string platform = settings.table.get("PLATFORM_NAME");
  support.native = build::supportsMacOS(settings.table);
  support.catalyst = !support.native && platform == "iphoneos" &&
                     settings.table.isYes("SUPPORTS_MACCATALYST");
  return support;
}

// Whether a Mac builds the selection for Mac Catalyst without being asked to
// (measured with Xcode 27.3 with -scheme and no -destination, and with
// platform=macOS). The program that a scheme runs decides it. Without one,
// a target that builds natively for macOS is taken before Mac Catalyst. Else
// the first target counts. What -sdk or SDKROOT= asks for is left out to see
// what the project wants.
bool prefersCatalyst(const Selection &selection) {
  const build::Request request = getProjectRequest(selection.request);

  if (selection.runnable.target)
    return getMacSupport(selection.runnable, request).catalyst;

  if (!selection.scheme)
    return !selection.targets.empty() &&
           getMacSupport(selection.targets[0], request).catalyst;

  bool catalyst = false;

  for (const SelectedTarget &selected : selection.targets) {
    const MacSupport support = getMacSupport(selected, request);

    if (support.native)
      return false;

    catalyst |= support.catalyst;
  }

  return catalyst;
}

// The SDK that -sdk or SDKROOT= on the command line names.
enum GivenSDK { NO_SDK, MACOS_SDK, OTHER_SDK };

GivenSDK getGivenSDK(const Selection &selection) {
  for (auto it = selection.commandLineSettings.rbegin();
       it != selection.commandLineSettings.rend(); ++it) {
    if (it->first != "SDKROOT")
      continue;

    sdk::SDK found;
    std::string error;
    return sdk::findSDK(it->second, found, error) &&
                   std::string(found.platform->name) == "macosx"
               ? MACOS_SDK
               : OTHER_SDK;
  }

  return NO_SDK;
}

std::string join(const std::vector<std::string> &items) {
  std::string out;

  for (const std::string &item : items)
    out += (out.empty() ? "" : " ") + item;

  return out;
}

} // unnamed namespace

build::Request getProjectRequest(const build::Request &request) {
  build::Request own = request;
  own.catalyst = false;
  own.macSDK.clear();
  own.companionSDK.clear();
  own.overrides.erase(
      std::remove_if(own.overrides.begin(), own.overrides.end(),
                     [](const std::pair<std::string, std::string> &setting) {
                       return setting.first == "SDKROOT";
                     }),
      own.overrides.end());
  return own;
}

std::string getNativeArch() {
#ifdef _WIN32
  std::string processor;
  platform::getEnvironment("PROCESSOR_ARCHITECTURE", processor);
  return processor == "ARM64" ? "arm64" : "x86_64";
#else
  struct utsname name;

  if (uname(&name) != 0)
    return "x86_64";

  const std::string machine = name.machine;

  if (machine == "aarch64" || machine == "arm64")
    return "arm64";

  if (machine == "amd64")
    return "x86_64";

  return machine;
#endif
}

bool selectTargets(const Options &options,
                   const project::Container &container,
                   Selection &selection, std::string &error) {
  selection = Selection();
  build::Request &request = selection.request;
  const char *user = getenv("USER");
  const char *home = getenv("HOME");
  request.user = user ? user : "";
  request.home = home ? home : "";
  request.nativeArch = getNativeArch();
  request.group = std::to_string(platform::getGroupId());
#ifndef _WIN32
  const struct group *primary = getgrgid(getgid());

  if (primary)
    request.group = primary->gr_name;
#endif

  for (char **entry = environ; *entry; ++entry) {
    const std::string variable = *entry;
    const size_t equals = variable.find('=');

    if (equals != std::string::npos)
      request.environment.push_back(std::make_pair(
          variable.substr(0, equals), variable.substr(equals + 1)));
  }

  // Colors on a terminal unless NO_COLOR is set (https://no-color.org).
  const char *noColor = getenv("NO_COLOR");
  request.colorDiagnostics =
      platform::isTerminal(1) && (!noColor || !*noColor);

  if (container.isWorkspace)
    request.workspaceDir = util::getDirName(container.path);

  request.configuration = options.configuration;

  if (!options.actions.empty())
    request.action = options.actions.back();

  // build-for-testing is a build of what the test action needs; scripts see
  // ACTION=build.
  if (std::find(options.actions.begin(), options.actions.end(),
                "build-for-testing") != options.actions.end()) {
    if (options.scheme.empty()) {
      error = "the action 'build-for-testing' needs -scheme";
      return false;
    }

    selection.forTesting = true;
    request.action = "build";
  }

  if (!options.xcconfig.empty() && util::isRegularFile(options.xcconfig))
    request.xcconfig = util::getRealPath(options.xcconfig);

  for (const auto &setting : options.settings)
    selection.commandLineSettings.push_back(setting);

  if (!options.sdk.empty()) {
    sdk::SDK found;
    std::string sdkError;
    const std::string name = sdk::findSDK(options.sdk, found, sdkError)
                                 ? found.canonicalName
                                 : options.sdk;
    selection.commandLineSettings.push_back(std::make_pair("SDKROOT", name));
  }

  request.archOption = !options.archs.empty();

  if (!options.archs.empty())
    selection.commandLineSettings.push_back(
        std::make_pair("ARCHS", join(options.archs)));

  request.overrides = selection.commandLineSettings;

  // The sanitizer options override the project, but not the command line or
  // -xcconfig, and -showBuildSettings does not show them (measured with
  // Xcode 27.3).
  if (!options.showBuildSettings) {
    const std::pair<const char *, const std::string *> sanitizers[] = {
        {"ENABLE_ADDRESS_SANITIZER", &options.addressSanitizer},
        {"ENABLE_THREAD_SANITIZER", &options.threadSanitizer},
        {"ENABLE_UNDEFINED_BEHAVIOR_SANITIZER",
         &options.undefinedBehaviorSanitizer}};
    auto position = request.overrides.begin();

    for (const auto &sanitizer : sanitizers) {
      if (!sanitizer.second->empty())
        position = std::next(request.overrides.insert(
            position, std::make_pair(sanitizer.first, *sanitizer.second)));
    }
  }

  // The action analyze is a build with the deep analyzer; scripts see
  // ACTION=build.
  const bool analyzes = request.action == "analyze";

  if (analyzes) {
    request.action = "build";
    request.overrides.push_back(
        std::make_pair("RUN_CLANG_STATIC_ANALYZER", "YES"));
    // The mode of this action replaces the one of the project, but not the
    // one of the command line.
    request.overrides.insert(
        request.overrides.begin(),
        std::make_pair(
            "CLANG_STATIC_ANALYZER_MODE",
            "$(CLANG_STATIC_ANALYZER_MODE_ON_ANALYZE_ACTION:default=deep)"));
  }

  // The build finds an SDK that -sdk gives as a path by its path, not by
  // the name that "Build settings from command line" shows.
  if (options.sdk.find('/') != std::string::npos) {
    for (auto &setting : request.overrides) {
      if (setting.first == "SDKROOT")
        setting.second =
            settings::escapeValue(util::getRealPath(options.sdk));
    }
  }

  if (!options.derivedDataPath.empty()) {
    request.derivedDataPath = platform::isAbsolutePath(options.derivedDataPath)
                                  ? options.derivedDataPath
                                  : util::getRealPath(".") + "/" +
                                        options.derivedDataPath;
  }

  if (!options.scheme.empty()) {
    selection.scheme = container.findScheme(
        options.scheme, !options.showBuildSettings && !options.list);

    if (!selection.scheme) {
      const std::string kind = container.isWorkspace ? "workspace" : "project";
      error = "The " + kind + " named \"" +
              (container.isWorkspace ? container.workspace.name
                                     : container.projects[0].name) +
              "\" does not contain a scheme named \"" + options.scheme +
              "\". The \"-list\" option can be used to find the names of the "
              "schemes in the " + kind + ".";
      return false;
    }

    // An action that installs builds what the scheme archives, for every
    // architecture, like Xcode for "Any Mac".
    const bool installs = build::isInstallAction(request.action);

    if (request.configuration.empty())
      request.configuration = selection.forTesting
                                  ? selection.scheme->testConfiguration
                              : installs
                                  ? selection.scheme->archiveConfiguration
                              : analyzes
                                  ? selection.scheme->analyzeConfiguration
                                  : selection.scheme->launchConfiguration;
    else
      checkConfiguration(container.projects[0], /*warn=*/false, selection);

    // Code coverage of the test action also applies to the other actions that
    // do not install. It overrides the project, but not the command line
    // (measured with Xcode 27.3).
    if (selection.scheme->testCoverage && !installs)
      request.overrides.insert(
          request.overrides.begin(),
          std::make_pair("CLANG_COVERAGE_MAPPING", "YES"));

    request.scheme = selection.scheme->name;
    request.activeArchOnly = !installs;
    request.genericDestination = installs;

    if (request.derivedDataPath.empty())
      request.derivedDataPath =
          util::joinPath(request.home,
                         "Library/Developer/Xcode/DerivedData/" +
                             build::getDerivedDataName(container.path));

    // Actions that install and workspaces use the layout of derived data
    // also then.
    if (!installs && !container.isWorkspace &&
        build::setsBuildRoot(container.projects[0]))
      request.derivedDataPath.clear();

    for (const project::BuildableReference *buildable :
         selection.scheme->getBuildables(
             selection.forTesting ? project::TEST
             : installs ? project::ARCHIVE
             : analyzes ? project::ANALYZE
                        : project::RUN)) {
      SelectedTarget selected;

      // Apple's xcodebuild leaves out a target that does not exist, without
      // a message (measured with Xcode 27.3).
      if (resolveBuildable(container, *selection.scheme, *buildable,
                           selected))
        selection.targets.push_back(selected);
    }

    if (selection.forTesting) {
      if (!readTestPlans(*selection.scheme, selection.testPlans,
                         selection.warnings, error))
        return false;

      if (!addTestTargets(container, selection) &&
          selection.testPlans.front().targets.empty())
        selection.warnings.push_back("warning: the scheme '" +
                                     options.scheme +
                                     "' has no test targets");
    }

    const project::BuildableReference &runnable = selection.scheme->runnable;
    SelectedTarget run;

    if (!runnable.blueprintName.empty() &&
        resolveBuildable(container, *selection.scheme, runnable, run))
      selection.runnable = run;

    if (selection.targets.empty()) {
      const std::string action = analyzes             ? "analyze"
                                 : request.action.empty() ? "build"
                                                          : request.action;
      error = "Scheme " + options.scheme +
              " is not currently configured for the " + action + " action.";
      return false;
    }

    // Without a destination, only -sdk or SDKROOT= of a macOS SDK leave the
    // choice to the project, and the actions that install take it for iOS
    // without one (measured with Xcode 27.3).
    const GivenSDK given = getGivenSDK(selection);
    request.catalyst = (given == MACOS_SDK || (given == NO_SDK && !installs)) &&
                       prefersCatalyst(selection);

    return true;
  }

  // -workspace without -scheme is an error of the options; this is a
  // workspace that xc-project-build found in the directory.
  if (container.isWorkspace) {
    error = "Unable to open workspace '" + util::getBaseName(container.path) +
            "', and no scheme name was provided.";
    return false;
  }

  const project::Project &project = container.projects[0];
  checkConfiguration(project, /*warn=*/true, selection);

  if (options.allTargets) {
    for (const project::Target *target : project.getTargets())
      selection.targets.push_back({&project, target});
  } else if (!options.targets.empty()) {
    for (const std::string &name : options.targets) {
      const project::Target *target = project.findTarget(name);

      if (!target) {
        error = "The project '" + util::getBaseName(project.path) +
                "' does not contain a target named '" + name + "'.";
        return false;
      }

      selection.targets.push_back({&project, target});
    }
  } else if (!project.getTargets().empty()) {
    selection.targets.push_back({&project, project.getTargets()[0]});
  }

  return true;
}

namespace {

// The SDK of the other system of a pair of an iOS and a watch app, for the
// same kind of destination, "" for other platforms.
std::string getCompanionSDK(const std::string &platform) {
  static const std::pair<const char *, const char *> Pairs[] = {
      {"iphoneos", "watchos"}, {"iphonesimulator", "watchsimulator"}};

  for (const auto &pair : Pairs) {
    if (platform == pair.first)
      return pair.second;

    if (platform == pair.second)
      return pair.first;
  }

  return std::string();
}

} // unnamed namespace

bool applyDestination(const std::string &destination, Selection &selection,
                      std::string &error) {
  std::vector<std::pair<std::string, std::string>> keys;
  size_t start = 0;

  while (start <= destination.size()) {
    size_t end = destination.find(',', start);

    if (end == std::string::npos)
      end = destination.size();

    std::string part = destination.substr(start, end - start);
    start = end + 1;

    if (part.compare(0, 8, "generic/") == 0) {
      keys.push_back(std::make_pair("generic", "1"));
      part.erase(0, 8);
    }

    const size_t equals = part.find('=');

    if (equals != std::string::npos)
      keys.push_back(std::make_pair(part.substr(0, equals),
                                    part.substr(equals + 1)));
  }

  bool generic = false;
  std::string platformName;
  std::string arch;
  std::string variant;
  std::string text;

  // Keys that only choose a device, of which there is no list here.
  std::vector<std::string> ignored;
  bool valid = true;

  for (const auto &key : keys) {
    text += (text.empty() ? "" : ", ") + key.first + ":" + key.second;

    if (key.first == "generic")
      generic = true;
    else if (key.first == "platform")
      platformName = key.second;
    else if (key.first == "arch")
      arch = key.second;
    else if (key.first == "variant")
      variant = key.second;
    else if (key.first == "id" || key.first == "OS" ||
             (key.first == "name" && key.second != "My Mac"))
      ignored.push_back(key.first + "=" + key.second);
    else if (key.first != "name")
      valid = false; // an unknown key
  }

  const bool catalystVariant =
      variant == "Mac Catalyst" || variant == "maccatalyst";

  // Other variants, such as "Designed for [iPad,iPhone]", are not built.
  if (!variant.empty() && !(catalystVariant && platformName == "macOS"))
    valid = false;

  sdk::SDK found;
  std::string sdkError;

  for (const sdk::Platform &platform : sdk::getPlatforms()) {
    if (!valid || platformName != platform.displayName ||
        !sdk::findSDK(platform.name, found, sdkError))
      continue;

    if (!arch.empty()) {
      const std::vector<std::string> archs =
          settings::splitList(platform.validArchs);

      if (std::find(archs.begin(), archs.end(), arch) == archs.end())
        continue;
    }

    for (const std::string &key : ignored)
      selection.warnings.push_back(
          "xcodebuild: warning: the " + key +
          " of -destination has no effect, the platform and arch= count");

    build::Request own = selection.request;
    bool catalyst = catalystVariant;

    if (platformName == "macOS" && variant.empty())
      catalyst = prefersCatalyst(selection);

    if (catalystVariant) {
      // As Apple's xcodebuild, a destination needs a target that supports
      // it.
      own.catalyst = true;
      bool supported = false;

      for (const SelectedTarget &selected : selection.targets) {
        build::TargetSettings settings;

        if (!getSettings(selected, own, settings, error))
          return false;

        supported |= settings.table.isYes("IS_MACCATALYST");
      }

      if (!supported)
        break;
    }

    selection.request.catalyst = catalyst;

    // For Mac Catalyst, each target gets the SDK that it needs. Else the SDK
    // of the destination is that of every target, except that a scheme with a
    // target of macOS leaves those that cannot build for macOS with theirs
    // (measured with Xcode 27.3 with a tool of macOS and an iOS app without
    // Mac Catalyst).
    if (!catalyst) {
      const build::Request project = getProjectRequest(selection.request);
      const bool hasMacTarget =
          platformName == "macOS" &&
          std::any_of(selection.targets.begin(), selection.targets.end(),
                      [&project](const SelectedTarget &selected) {
                        return getMacSupport(selected, project).native;
                      });

      if (hasMacTarget) {
        selection.request.macSDK = found.canonicalName;
      } else {
        // -sdk and SDKROOT= count for all targets.
        if (getGivenSDK(selection) == NO_SDK)
          selection.request.companionSDK = getCompanionSDK(platform.name);

        selection.request.overrides.push_back(
            std::make_pair("SDKROOT", found.canonicalName));
      }
    }

    // A scheme builds the active architecture of a destination; a generic
    // one has none, like "Any iOS Device".
    const bool installs =
        build::isInstallAction(selection.request.action);
    selection.request.activeArchOnly =
        selection.scheme && !generic && !installs;
    selection.request.genericDestination =
        generic || (selection.scheme && installs);

    if (!arch.empty())
      selection.request.nativeArch = arch;

    return true;
  }

  error = "Unable to find a destination matching the provided destination "
          "specifier:\n\t\t{ " + text + " }";
  return false;
}

} // namespace program
