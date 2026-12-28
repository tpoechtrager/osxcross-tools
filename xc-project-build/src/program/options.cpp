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


#include "program/options.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

#include "common/base/util/text.h"

namespace program {
namespace {

const char *const Actions[] = {
    "build",      "build-for-testing", "analyze", "archive", "test",
    "test-without-building", "install", "installhdrs", "installsrc", "clean",
    "docbuild",
};

bool isYesOrNo(const std::string &value) {
  std::string upper;

  for (char c : value)
    upper += static_cast<char>(toupper(static_cast<unsigned char>(c)));

  return upper == "YES" || upper == "NO";
}

// NAME=value, split at the first '='. The name may have any characters and
// ends before a '['. Apple's xcodebuild has no conditions here:
// "X[sdk=macosx*]=1" sets X to "macosx*]=1".
bool isSetting(const std::string &arg, std::string &name,
               std::string &value) {
  const size_t equals = arg.find('=');

  if (equals == std::string::npos || arg[0] == '-')
    return false;

  name = util::trimBlanks(arg.substr(0, std::min(equals, arg.find('['))));
  value = arg.substr(equals + 1);
  return true;
}

// The flags of the sanitizer options take YES or NO. Apple's messages name
// them without "enable".
bool checkSanitizer(const std::string &value, const char *flag,
                    std::string &error) {
  if (value.empty() || isYesOrNo(value))
    return true;

  error = std::string("The flag -") + flag +
          " must be supplied with an argument YES or NO";
  return false;
}

// The user defaults of Xcode that turn off the sandboxes of SwiftPM, as
// -Name=YES or -Name YES. False for another argument.
bool parseSandboxDefault(const std::vector<std::string> &args, size_t &i,
                         Options &options) {
  const std::string &arg = args[i];
  const size_t equals = arg.find('=');
  const std::string name = arg.substr(0, equals);
  const bool manifest = name == "-IDEPackageSupportDisableManifestSandbox";

  // Plugins are not run.
  if (!manifest && name != "-IDEPackageSupportDisablePluginExecutionSandbox")
    return false;

  std::string value;

  if (equals != std::string::npos)
    value = arg.substr(equals + 1);
  else if (i + 1 < args.size())
    value = args[++i];

  if (manifest)
    options.disableManifestSandbox =
        value == "YES" || value == "yes" || value == "true" || value == "1";

  return true;
}

// The last value of a setting counts; $(inherited) in it does not stand for
// the earlier ones.
void addSetting(const std::string &name, const std::string &value,
                Options &options) {
  // Apple's xcodebuild ignores "=1".
  if (name.empty())
    return;

  for (auto &setting : options.settings) {
    if (setting.first == name) {
      setting.second = value;
      return;
    }
  }

  options.settings.push_back(std::make_pair(name, value));
}

} // unnamed namespace

bool isAction(const std::string &name) {
  for (const char *action : Actions) {
    if (name == action)
      return true;
  }

  return false;
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  options = Options();

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    // The options that take a value: where it goes.
    std::string *value = nullptr;
    std::vector<std::string> *values = nullptr;

    if (arg == "-project")
      value = &options.project;
    else if (arg == "-workspace")
      value = &options.workspace;
    else if (arg == "-scheme")
      value = &options.scheme;
    else if (arg == "-target")
      values = &options.targets;
    else if (arg == "-configuration")
      value = &options.configuration;
    else if (arg == "-sdk") {
      // Without a value, -version prints all SDKs.
      if (i + 1 >= args.size()) {
        options.sdkVersions = true;
        continue;
      }

      value = &options.sdk;
    }
    else if (arg == "-arch")
      values = &options.archs;
    else if (arg == "-destination")
      values = &options.destinations;
    else if (arg == "-xcconfig")
      value = &options.xcconfig;
    else if (arg == "-derivedDataPath")
      value = &options.derivedDataPath;
    else if (arg == "-clonedSourcePackagesDirPath")
      value = &options.clonedSourcePackagesDirPath;
    else if (arg == "-archivePath")
      value = &options.archivePath;
    else if (arg == "-exportPath")
      value = &options.exportPath;
    else if (arg == "-exportOptionsPlist")
      value = &options.exportOptionsPlist;
    else if (arg == "-compileCommands")
      value = &options.compileCommands;
    else if (arg == "-provisioningProfilePath")
      values = &options.provisioningProfilePaths;
    else if (arg == "-enableAddressSanitizer")
      value = &options.addressSanitizer;
    else if (arg == "-enableThreadSanitizer")
      value = &options.threadSanitizer;
    else if (arg == "-enableUndefinedBehaviorSanitizer")
      value = &options.undefinedBehaviorSanitizer;

    if (value || values || arg == "-jobs") {
      if (i + 1 >= args.size()) {
        error = "option '" + arg + "' requires an argument";
        return false;
      }

      const std::string &next = args[++i];

      if (value) {
        *value = next;
      } else if (values) {
        values->push_back(next);
      } else {
        char *end = nullptr;
        const long jobs = strtol(next.c_str(), &end, 10);

        if (next.empty() || *end || jobs < 1 || jobs > 65536) {
          error = "invalid number of jobs '" + next + "'";
          return false;
        }

        options.jobs = static_cast<int>(jobs);
      }

      continue;
    }

    if (parseSandboxDefault(args, i, options))
      continue;

    std::string name;
    std::string settingValue;

    // Plugins and macros of packages are not run, so there is nothing to
    // validate.
    if (arg == "-skipPackagePluginValidation" || arg == "-skipMacroValidation")
      continue;

    if (arg == "-resolvePackageDependencies")
      options.resolvePackageDependencies = true;
    else if (arg == "-disableAutomaticPackageResolution" ||
             arg == "-onlyUsePackageVersionsFromResolvedFile")
      options.disableAutomaticPackageResolution = true;
    else if (arg == "-skipPackageUpdates")
      options.skipPackageUpdates = true;
    else if (arg == "-alltargets")
      options.allTargets = true;
    else if (arg == "-list")
      options.list = true;
    else if (arg == "-json")
      options.json = true;
    else if (arg == "-version")
      options.xcodeVersion = true;
    else if (arg == "-showdestinations")
      options.showDestinations = true;
    else if (arg == "-showTestPlans")
      options.showTestPlans = true;
    else if (arg == "-showsdks")
      options.showSDKs = true;
    else if (arg == "-help")
      options.help = true;
    else if (arg == "-usage")
      options.usage = true;
    else if (arg == "-license") {
      options.license = true;

      if (i + 1 < args.size() && args[i + 1][0] != '-')
        options.licenseAction = args[++i];
    }
    else if (arg == "-exportArchive")
      options.exportArchive = true;
    else if (arg == "-showBuildSettings")
      options.showBuildSettings = true;
    else if (arg == "-dry-run" || arg == "-n")
      options.dryRun = true;
    else if (arg == "-quiet")
      options.quiet = true;
    else if (arg == "-showBuildTimingSummary")
      options.showBuildTimingSummary = true;
    else if (arg == "-verbose")
      options.verbose = true;
    else if (arg == "--version") {
      options.version = true;
      return true;
    }
    else if (arg == "-parallelizeTargets" ||
             arg == "-hideShellScriptEnvironment")
      continue;
    else if (isSetting(arg, name, settingValue))
      addSetting(name, settingValue, options);
    else if (!arg.empty() && arg[0] == '-') {
      error = "invalid option '" + arg + "'";
      return false;
    } else {
      options.actions.push_back(arg);
    }
  }

  return true;
}

bool checkOptions(const Options &options, std::string &error) {
  // An export reads no project, so that the checks of builds do not apply.
  if (options.exportArchive) {
    const char *const missing =
        options.exportOptionsPlist.empty() ? "-exportOptionsPlist"
        : options.archivePath.empty()      ? "-archivePath"
        : options.exportPath.empty()       ? "-exportPath"
                                           : nullptr;

    if (!missing)
      return true;

    error = std::string("The flag ") + missing +
            " is required when specifying -exportArchive." +
            (options.exportPath.empty() && !options.archivePath.empty() &&
                     !options.exportOptionsPlist.empty()
                 ? " Distribution driver requires destination path."
                 : "");
    return false;
  }

  if (options.sdkVersions) {
    error = "option '-sdk' requires an argument";
    return false;
  }

  if (!checkSanitizer(options.addressSanitizer, "addressSanitizerEnabled",
                      error) ||
      !checkSanitizer(options.threadSanitizer, "threadSanitizerEnabled",
                      error) ||
      !checkSanitizer(options.undefinedBehaviorSanitizer,
                      "undefinedBehaviorSanitizerEnabled", error))
    return false;

  if (!options.project.empty() && !options.workspace.empty()) {
    error = "The -project and -workspace options cannot be used together.";
    return false;
  }

  if (options.allTargets && !options.targets.empty()) {
    error = "You cannot specify -alltargets and also specify individual "
            "targets.";
    return false;
  }

  if (!options.scheme.empty() &&
      std::find(options.actions.begin(), options.actions.end(),
                "installsrc") != options.actions.end()) {
    error = "Cannot use the installsrc action with -scheme.";
    return false;
  }

  if (!options.scheme.empty() && options.allTargets) {
    error = "You cannot specify both a scheme and -alltargets.";
    return false;
  }

  if (!options.scheme.empty() && !options.targets.empty()) {
    error = "You cannot specify both a scheme and targets.";
    return false;
  }

  // The two spaces are in Apple's message.
  if (!options.workspace.empty() && options.scheme.empty() &&
      !options.list) {
    error = "If you specify a workspace then you must also specify a "
            "scheme.  Use -list to see the schemes in this workspace.";
    return false;
  }

  if (!options.derivedDataPath.empty() && options.scheme.empty()) {
    error = "The flag -scheme, -testProductsPath, or -xctestrun is required "
            "when specifying -derivedDataPath.";
    return false;
  }

  if (!options.archivePath.empty() && options.scheme.empty()) {
    error = "The flag -scheme is required when specifying -archivePath but "
            "not -exportArchive.";
    return false;
  }

  return true;
}

} // namespace program
