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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_OPTIONS_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_OPTIONS_H

// The command line of xc-project-build:
//
//   xc-project-build [-project P | -workspace W]
//                    [-scheme S | -target T... | -alltargets]
//                    [-configuration C] [-sdk SDK] [-arch A]...
//                    [-destination D] [-xcconfig F] [-derivedDataPath D]
//                    [-archivePath A] [-provisioningProfilePath P]...
//                    [NAME=value]... [-list | -showBuildSettings] [-json]
//                    [-dry-run] [action]...
//   xc-project-build -exportArchive -archivePath A -exportPath D
//                    -exportOptionsPlist F [-provisioningProfilePath P]...
//   xc-project-build --version

#include <string>
#include <utility>
#include <vector>

#include "plan/script-tools.h"

namespace program {

struct Options {
  Options()
      : allTargets(false), exportArchive(false), list(false), json(false),
        showBuildSettings(false), dryRun(false), quiet(false),
        showBuildTimingSummary(false), verbose(false), version(false),
        xcodeVersion(false), sdkVersions(false), showSDKs(false),
        showDestinations(false),
        help(false), usage(false), license(false), jobs(0) {}

  std::string project;
  std::string workspace;
  std::string scheme;
  std::vector<std::string> targets;
  bool allTargets;
  std::string configuration;
  std::string sdk;
  std::vector<std::string> archs;
  std::vector<std::string> destinations;
  std::string xcconfig;
  // The values of -enableAddressSanitizer, -enableThreadSanitizer and
  // -enableUndefinedBehaviorSanitizer; empty if the option was not given.
  std::string addressSanitizer;
  std::string threadSanitizer;
  std::string undefinedBehaviorSanitizer;
  std::string derivedDataPath;
  // Swift packages.
  std::string clonedSourcePackagesDirPath;
  bool resolvePackageDependencies = false;
  bool disableAutomaticPackageResolution = false;
  bool skipPackageUpdates = false;
  bool disableManifestSandbox = false;
  std::string archivePath;
  // -compileCommands (extension): the compilation database to write.
  std::string compileCommands;
  // -provisioningProfilePath (extension, repeatable): profiles and
  // directories of profiles that are searched besides the default ones.
  std::vector<std::string> provisioningProfilePaths;
  // -exportArchive, with the two options that only it has.
  bool exportArchive;
  std::string exportPath;
  std::string exportOptionsPlist;
  // NAME=value, in the order of the command line.
  std::vector<std::pair<std::string, std::string>> settings;
  // build, clean, ...; unknown names too, which Apple's xcodebuild
  // reports after the invocation line.
  std::vector<std::string> actions;
  bool list;
  bool json;
  bool showBuildSettings;
  bool dryRun;
  bool quiet;
  bool showBuildTimingSummary;
  bool verbose;
  // --version, which Apple's xcodebuild does not have; the arguments
  // after it are not read. Its -version is something else.
  bool version;
  // Apple's -version, and whether -sdk has no value.
  bool xcodeVersion;
  bool sdkVersions;
  bool showSDKs;
  bool showDestinations;
  bool showTestPlans = false;
  bool help;
  bool usage;
  bool license;
  std::string licenseAction; // the argument after -license, or empty
  int jobs;
  // Not an option: the tools that scripts get, set by the program.
  plan::ScriptTools scriptTools;
};

// Reads the arguments after the program name. On an error, returns false
// with a message such as "invalid option '-foo'", after which Apple's
// xcodebuild prints its usage.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

// Checks the options that exclude or require each other, such as -scheme
// and -alltargets. False with Apple's message.
bool checkOptions(const Options &options, std::string &error);

// True for the build actions of Apple's xcodebuild (build, clean, archive,
// ...).
bool isAction(const std::string &name);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_OPTIONS_H
