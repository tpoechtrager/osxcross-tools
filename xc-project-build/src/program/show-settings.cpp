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


#include "program/show-settings.h"

#include <map>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/json/json.h"

namespace program {

std::string formatCommandLineSettings(
    const std::vector<std::pair<std::string, std::string>> &settings) {
  if (settings.empty())
    return std::string();

  // A setting given twice shows its last value.
  std::map<std::string, std::string> sorted;

  for (const auto &setting : settings)
    sorted[setting.first] = setting.second;

  std::string out = "Build settings from command line:\n";

  for (const auto &setting : sorted)
    out += "    " + setting.first + " = " + setting.second + "\n";

  return out + "\n";
}

std::string formatConfigurationFile(const std::string &name,
                                    const settings::XCConfig &config) {
  // A setting that only conditional lines assign is empty: Apple's
  // xcodebuild shows P_SDK = for P_SDK[sdk=macosx*] = mac.
  std::map<std::string, std::string> values;

  for (const settings::Assignment &assignment : config.assignments) {
    if (assignment.conditions.empty())
      values[assignment.name] = assignment.value;
    else
      values.insert(std::make_pair(assignment.name, std::string()));
  }

  std::string out = "Build settings from configuration file '" + name +
                    "':\n";

  for (const auto &value : values)
    out += "    " + value.first + " = " + value.second + "\n";

  return out + "\n";
}

std::string formatBuildSettings(const std::vector<SettingsBlock> &blocks) {
  std::string out;

  for (const SettingsBlock &block : blocks) {
    out += "Build settings for action " + block.action + " and target " +
           block.target + ":\n";

    for (const std::string &name : block.table->getNames())
      out += "    " + name + " = " + block.table->get(name) + "\n";

    out += "\n";
  }

  return out;
}

std::string formatBuildSettingsJSON(const std::vector<SettingsBlock> &blocks) {
  plist::Value root = plist::makeArray();

  for (const SettingsBlock &block : blocks) {
    plist::Value values = plist::makeDict();

    for (const std::string &name : block.table->getNames())
      values.set(name, plist::makeString(block.table->get(name)));

    plist::Value entry = plist::makeDict();
    entry.set("action", plist::makeString(block.action));
    entry.set("buildSettings", values);
    entry.set("target", plist::makeString(block.target));
    root.append(entry);
  }

  return json::write(root);
}

} // namespace program
