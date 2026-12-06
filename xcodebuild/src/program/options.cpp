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


#include "program/options.h"

#include <cstdlib>
#include <string>
#include <vector>

#include "settings/assignment.h"

namespace program {
namespace {

const char *const Actions[] = {
    "build",      "build-for-testing", "analyze", "archive", "test",
    "test-without-building", "install", "installsrc", "clean", "docbuild",
};

// NAME=value with a setting name (with conditions) before the '='.
bool isSetting(const std::string &arg, std::string &name,
               std::string &value) {
  if (arg.empty() || arg[0] == '-')
    return false;

  // The '=' after the brackets of the conditions.
  size_t equals = arg.find_first_of("[=");

  while (equals != std::string::npos && arg[equals] == '[') {
    const size_t close = arg.find(']', equals);
    equals = close == std::string::npos ? close
                                        : arg.find_first_of("[=", close);
  }

  if (equals == std::string::npos)
    return false;

  settings::Assignment assignment;

  if (!settings::parseKey(arg.substr(0, equals), assignment))
    return false;

  name = arg.substr(0, equals);
  value = arg.substr(equals + 1);
  return true;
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
    else if (arg == "-sdk")
      value = &options.sdk;
    else if (arg == "-arch")
      values = &options.archs;
    else if (arg == "-destination")
      value = &options.destination;
    else if (arg == "-xcconfig")
      value = &options.xcconfig;
    else if (arg == "-derivedDataPath")
      value = &options.derivedDataPath;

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

    std::string name;
    std::string settingValue;

    if (arg == "-alltargets")
      options.allTargets = true;
    else if (arg == "-list")
      options.list = true;
    else if (arg == "-json")
      options.json = true;
    else if (arg == "-showBuildSettings")
      options.showBuildSettings = true;
    else if (arg == "-dry-run" || arg == "-n")
      options.dryRun = true;
    else if (arg == "-quiet")
      options.quiet = true;
    else if (arg == "-verbose")
      options.verbose = true;
    else if (arg == "-parallelizeTargets" ||
             arg == "-hideShellScriptEnvironment")
      continue;
    else if (isSetting(arg, name, settingValue))
      options.settings.push_back(std::make_pair(name, settingValue));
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
  if (!options.project.empty() && !options.workspace.empty()) {
    error = "The -project and -workspace options cannot be used together.";
    return false;
  }

  if (options.allTargets && !options.targets.empty()) {
    error = "You cannot specify -alltargets and also specify individual "
            "targets.";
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

  return true;
}

} // namespace program
