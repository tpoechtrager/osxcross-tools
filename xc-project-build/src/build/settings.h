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


#ifndef OSXCROSS_XC_PROJECT_BUILD_BUILD_SETTINGS_H
#define OSXCROSS_XC_PROJECT_BUILD_BUILD_SETTINGS_H

// The build settings of a target in a configuration. The levels, from the
// lowest to the highest:
//
//   0. environment variables, which only references see
//   1. the environment and what the build is (ACTION, TARGET_NAME, ...)
//   2. defaults, product type and platform (build/defaults.h)
//   3. the .xcconfig of the project's configuration, then its settings
//   4. the .xcconfig of the target's configuration, then its settings
//   5. the command line (NAME=value, -sdk, -arch)
//   6. the file of -xcconfig, which overrides also the command line
//   7. the settings that are added to those of the project
//      (HEADER_SEARCH_PATHS), the SDK (SDKROOT as a path), and ARCHS for a
//      build of the active architecture
//
// Conditions are matched against the configuration, the SDK's canonical
// name and the architecture (CURRENT_ARCH).

#include <string>
#include <utility>
#include <vector>

#include "project/project.h"
#include "sdk/sdk.h"
#include "settings/table.h"

namespace build {

// What the command line asks for, besides the targets.
struct Request {
  Request() : action("build"), activeArchOnly(false),
              genericDestination(false), colorDiagnostics(false) {}

  std::string action;        // "build", "install", ...
  std::string configuration; // empty: the default of the project
  // NAME=value from the command line in its order, with -sdk as SDKROOT
  // and -arch as ARCHS.
  std::vector<std::pair<std::string, std::string>> overrides;
  std::string xcconfig;        // -xcconfig, an absolute path
  std::string derivedDataPath; // where SYMROOT and OBJROOT go; empty for
                               // build/ in the project directory
  // The directory of the workspace that the build is for; empty for a
  // project on its own. WORKSPACE_DIR is this directory, or the project.
  std::string workspaceDir;
  // The environment variables, which settings can refer to.
  std::vector<std::pair<std::string, std::string>> environment;
  std::string user;
  std::string home;
  std::string nativeArch; // the architecture of this machine
  std::string group;      // the primary group of the user
  // With -scheme, its name: an action that installs builds into
  // ArchiveIntermediates/<scheme> of the derived data.
  std::string scheme;
  // Builds of a scheme build only nativeArch if ONLY_ACTIVE_ARCH is YES
  // and ARCHS has it, as Xcode does for the run destination "My Mac".
  bool activeArchOnly;
  // -arch was given, which wins over the active architecture.
  bool archOption = false;
  // A generic destination (-destination generic/platform=...) builds all
  // ARCHS: ONLY_ACTIVE_ARCH is NO whatever the project sets (measured
  // with the tool project and generic/platform=macOS).
  bool genericDestination;
  // The destination is Mac Catalyst: a target with SUPPORTS_MACCATALYST =
  // YES is built for it, others for their own SDKROOT. SDK_VARIANT =
  // iosmac on the command line does the same.
  bool catalyst = false;
  // The SDK of macOS for the targets that can build for it, the others keep
  // their SDKROOT: platform=macOS with a scheme that has targets of both. An
  // SDKROOT in the overrides goes first.
  std::string macSDK;
  // The SDK of watchOS or iOS, the other one than that of the -destination:
  // the targets of that system, which cannot build for the destination, are
  // built with it (an iOS app with a watch app).
  std::string companionSDK;
  // The default of COLOR_DIAGNOSTICS (extension): Apple's xcodebuild has
  // NO also on a terminal, this one YES there.
  bool colorDiagnostics;
};

struct TargetSettings {
  TargetSettings() : haveSDK(false) {}

  settings::Table table;
  std::string configuration; // the one that was used
  sdk::SDK sdk;
  bool haveSDK;
  std::vector<std::string> warnings;
  // Why the build has no architecture to build, empty if it has some.
  std::string archWarning;
};

// The configuration a request uses for a project: the requested one, or
// the default of the project.
std::string getConfiguration(const project::Project &project,
                             const Request &request);

// The name of the DerivedData directory of a project or workspace path, as
// Xcode makes it: "tool-brzwmehcmhdublceixbsmjxlroyj".
std::string getDerivedDataName(const std::string &path);

// True if a configuration of the project or of one of its targets assigns
// SYMROOT or OBJROOT, whether or not it is the one that is built. Such a
// project of -project keeps its own layout instead of that of derived data,
// for all projects of the build (measured with Xcode 27.3).
bool setsBuildRoot(const project::Project &project);

// True if the settings are for macOS or name it in SUPPORTED_PLATFORMS.
bool supportsMacOS(const settings::Table &table);

// Builds the settings of a target. An SDK that cannot be found is a
// warning, and the settings of the platform that the SDK name names are
// used. False with a message if an .xcconfig file cannot be read or the
// configuration does not exist.
bool makeSettings(const project::Project &project,
                  const project::Target &target, const Request &request,
                  TargetSettings &result, std::string &error);

// Makes the relative directories of a build absolute, from SRCROOT as
// Apple's xcodebuild does. Without this they would be found from the current
// directory, the commands of the steps from the project directory.
void resolveBuildPaths(settings::Table &table);

} // namespace build

#endif // OSXCROSS_XC_PROJECT_BUILD_BUILD_SETTINGS_H
