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



#include "harness/settings.h"

#include "harness/program.h"
#include "harness/sdk.h"

namespace harness {
namespace {

const char *const Undefined = "<undefined>";

} // unnamed namespace

std::string SettingsResult::get(const std::string &target,
                                const std::string &name) const {
  for (const SettingsBlock &block : blocks) {
    if (block.target != target)
      continue;

    auto it = block.settings.find(name);
    return it == block.settings.end() ? Undefined : it->second;
  }

  return Undefined;
}

std::string SettingsResult::get(const std::string &name) const {
  if (blocks.empty())
    return Undefined;

  return get(blocks[0].target, name);
}

std::vector<std::string> SettingsResult::targets() const {
  std::vector<std::string> names;

  for (const SettingsBlock &block : blocks)
    names.push_back(block.target);

  return names;
}

std::vector<SettingsBlock> parseSettings(const std::string &text) {
  std::vector<SettingsBlock> blocks;
  const std::string header = "Build settings for action ";
  size_t pos = 0;

  while (pos < text.size()) {
    size_t end = text.find('\n', pos);

    if (end == std::string::npos)
      end = text.size();

    const std::string line = text.substr(pos, end - pos);
    pos = end + 1;

    if (line.compare(0, header.size(), header) == 0) {
      // "... build and target NAME:"
      const std::string marker = " and target ";
      const size_t at = line.find(marker);
      SettingsBlock block;

      if (at != std::string::npos && line.size() > 0 &&
          line[line.size() - 1] == ':')
        block.target = line.substr(at + marker.size(),
                                   line.size() - at - marker.size() - 1);

      blocks.push_back(block);
    } else if (!blocks.empty() && line.compare(0, 4, "    ") == 0) {
      const size_t equals = line.find(" = ");

      if (equals != std::string::npos)
        blocks.back().settings[line.substr(4, equals - 4)] =
            line.substr(equals + 3);
      else if (line.size() > 5 && line.compare(line.size() - 2, 2, " =") == 0)
        blocks.back().settings[line.substr(4, line.size() - 6)] = "";
    }
  }

  return blocks;
}

SettingsResult showBuildSettings(const std::string &project,
                                 const std::vector<std::string> &args) {
  std::vector<std::string> arguments = args;
  arguments.push_back("-showBuildSettings");
  const std::string bin = makeFakeSDKs();
  SettingsResult result;
  result.run = runXcodebuild(arguments, projectDir(project),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
  result.blocks = parseSettings(result.run.out);
  return result;
}

} // namespace harness
