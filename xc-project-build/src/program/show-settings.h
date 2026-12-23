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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SHOW_SETTINGS_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SHOW_SETTINGS_H

// The output of -showBuildSettings and -showBuildSettings -json.

#include <string>
#include <utility>
#include <vector>

#include "settings/table.h"
#include "settings/xcconfig.h"

namespace program {

struct SettingsBlock {
  std::string action;
  std::string target;
  const settings::Table *table;
};

// "Build settings from command line:" with the settings sorted by name,
// and an empty line; nothing if there are none.
std::string formatCommandLineSettings(
    const std::vector<std::pair<std::string, std::string>> &settings);

// "Build settings from configuration file 'F':" with the settings of the
// file given with -xcconfig and its includes, sorted by name, and an empty
// line. The value is that of the last line without conditions (measured
// with -xcconfig). 'name' is the path as given on the command line.
std::string formatConfigurationFile(const std::string &name,
                                    const settings::XCConfig &config);

// "Build settings for action build and target tool:" and the settings,
// sorted by name, for each block.
std::string formatBuildSettings(const std::vector<SettingsBlock> &blocks);

std::string formatBuildSettingsJSON(const std::vector<SettingsBlock> &blocks);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SHOW_SETTINGS_H
