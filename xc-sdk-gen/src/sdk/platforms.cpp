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

#include "sdk/platforms.h"

#include <algorithm>

namespace sdk {

const std::vector<PlatformName> &platformNames() {
  static const std::vector<PlatformName> Names = [] {
    const PlatformName list[] = {
        {"macos", "MacOSX"},
        {"ios", "iPhoneOS"},
        {"ios-simulator", "iPhoneSimulator"},
        {"tvos", "AppleTVOS"},
        {"tvos-simulator", "AppleTVSimulator"},
        {"watchos", "WatchOS"},
        {"watchos-simulator", "WatchSimulator"},
        {"xros", "XROS"},
        {"xros-simulator", "XRSimulator"},
    };
    return std::vector<PlatformName>(
        list, list + sizeof(list) / sizeof(list[0]));
  }();
  return Names;
}

std::string optionList() {
  std::string text;

  for (const PlatformName &name : platformNames()) {
    if (!text.empty())
      text += ", ";

    text += name.option;
  }

  return text;
}

bool platformDirectories(const std::vector<std::string> &options,
                         std::vector<std::string> &directories,
                         std::string &unknown) {
  directories.clear();

  for (const std::string &option : options) {
    if (option == "all") {
      for (const PlatformName &name : platformNames()) {
        if (std::find(directories.begin(), directories.end(),
                      name.directory) == directories.end())
          directories.push_back(name.directory);
      }

      continue;
    }

    bool found = false;

    for (const PlatformName &name : platformNames()) {
      if (option == name.option) {
        found = true;

        if (std::find(directories.begin(), directories.end(),
                      name.directory) == directories.end())
          directories.push_back(name.directory);
      }
    }

    if (!found) {
      unknown = option;
      return false;
    }
  }

  return true;
}

std::string optionOf(const std::string &directory) {
  for (const PlatformName &name : platformNames()) {
    if (directory == name.directory)
      return name.option;
  }

  return std::string();
}

} // namespace sdk
