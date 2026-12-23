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



#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SETTINGS_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SETTINGS_H

// -showBuildSettings of a test project, with the output split into the
// settings of each target.

#include <map>
#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

struct SettingsBlock {
  std::string target;
  std::map<std::string, std::string> settings;
};

struct SettingsResult {
  ut::RunResult run;
  // The "Build settings from command line" or "from configuration file"
  // lines are not in blocks.
  std::vector<SettingsBlock> blocks;

  // The value of a setting of a target; "<undefined>" if the target or the
  // setting is not in the output (a setting can be empty, so "" cannot say
  // that).
  std::string get(const std::string &target, const std::string &name) const;
  // The first target.
  std::string get(const std::string &name) const;
  // The names of the targets in the order of the output.
  std::vector<std::string> targets() const;
};

// Runs xc-project-build with "-showBuildSettings" and the arguments in the test
// project 'project', with the fake SDKs of harness/sdk.h in PATH.
SettingsResult showBuildSettings(const std::string &project,
                                 const std::vector<std::string> &args);

// The text of "-showBuildSettings" output in blocks.
std::vector<SettingsBlock> parseSettings(const std::string &text);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SETTINGS_H
