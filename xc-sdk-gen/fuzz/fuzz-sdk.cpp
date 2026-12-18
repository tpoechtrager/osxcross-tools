/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

// libFuzzer target for the rules of src/sdk (see fuzz.cpp for the others).
// The input is cut into lines that are used as paths and names. Crashes,
// hangs and sanitizer reports are not fine.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sdk/additions.h"
#include "sdk/choose.h"
#include "sdk/path.h"
#include "sdk/platforms.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::vector<std::string> lines(1);

  for (size_t i = 0; i < size; i++) {
    if (data[i] == '\n')
      lines.push_back(std::string());
    else
      lines.back().push_back(static_cast<char>(data[i]));
  }

  std::vector<std::string> directories;
  std::vector<std::pair<std::string, std::string> > links;

  for (size_t i = 0; i < lines.size(); i++) {
    const std::string &line = lines[i];
    sdk::classify(line);
    sdk::stripDotSlash(line);
    sdk::isAppName(line);
    sdk::mayContainSdk(line);
    sdk::optionOf(line);

    if (i % 2 == 0)
      directories.push_back(line);
    else
      links.push_back(std::make_pair(line, lines[i - 1]));
  }

  for (const sdk::PlatformName &platform : sdk::platformNames()) {
    sdk::chooseSdks(platform.directory, directories, links);
    sdk::chooseSdks(platform.option, directories, links);
  }

  std::vector<sdk::ToolchainEntry> toolchain;

  for (size_t i = 0; i < lines.size(); i++) {
    sdk::ToolchainEntry entry;
    entry.path = lines[i];
    entry.type = i % 3 == 0 ? sdk::ToolchainEntry::DIRECTORY
                            : i % 3 == 1 ? sdk::ToolchainEntry::FILE
                                         : sdk::ToolchainEntry::SYMLINK;
    entry.link = lines[(i + 1) % lines.size()];
    toolchain.push_back(entry);
  }

  for (int mask = 0; mask < 4; mask++)
    sdk::planAdditions(toolchain, (mask & 1) != 0, (mask & 2) != 0);

  std::string unknown;
  std::vector<std::string> out;
  sdk::platformDirectories(lines, out, unknown);
  sdk::parentDirectories(lines[0]);
  return 0;
}
