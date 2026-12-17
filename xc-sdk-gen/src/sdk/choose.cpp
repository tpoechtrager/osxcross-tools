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

#include "sdk/choose.h"

#include <algorithm>
#include <map>
#include <set>

namespace sdk {

namespace {

bool startsWith(const std::string &text, const std::string &prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

// <prefix>[0-9]*.sdk
bool matches(const std::string &name, const std::string &prefix) {
  return name.size() >= prefix.size() + 5 && startsWith(name, prefix) &&
         name[prefix.size()] >= '0' && name[prefix.size()] <= '9' &&
         name.compare(name.size() - 4, 4, ".sdk") == 0;
}

// The name that a link leads to inside the SDKs directory, or empty: the
// target may be written as "X", "./X" or "../SDKs/X". A path that leaves
// the SDKs directory and does not end in it again does not count.
std::string linkedName(const std::string &target) {
  std::vector<std::string> parts(1, "SDKs");
  size_t start = 0;

  while (start <= target.size()) {
    size_t slash = target.find('/', start);

    if (slash == std::string::npos)
      slash = target.size();

    std::string part = target.substr(start, slash - start);

    if (part == "..") {
      // Only back out of a directory that this path came in by.
      if (parts.empty())
        return std::string();

      parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }

    start = slash + 1;
  }

  return parts.size() == 2 && parts[0] == "SDKs" ? parts[1] : std::string();
}

size_t dots(const std::string &name, const std::string &platform) {
  std::string version = name.substr(0, name.size() - 4);

  // As the script strips them, in this order.
  for (const std::string &prefix :
       {std::string("MacOSX"), std::string("MacOS"), platform}) {
    if (startsWith(version, prefix))
      version = version.substr(prefix.size());
  }

  return static_cast<size_t>(std::count(version.begin(), version.end(), '.'));
}

} // unnamed namespace

std::vector<std::string> sdkPrefixes(const std::string &platform) {
  std::vector<std::string> prefixes;

  if (platform == "MacOSX") {
    prefixes.push_back("MacOS");
    prefixes.push_back("MacOSX");
  } else {
    prefixes.push_back(platform);
  }

  return prefixes;
}

std::vector<SdkChoice>
chooseSdks(const std::string &platform,
           const std::vector<std::string> &directories,
           const std::vector<std::pair<std::string, std::string> > &links) {
  std::set<std::string> physical(directories.begin(), directories.end());
  std::map<std::string, std::string> linkTargets;

  for (const auto &link : links)
    linkTargets[link.first] = linkedName(link.second);

  std::vector<std::string> names(directories);

  for (const auto &link : links)
    names.push_back(link.first);

  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());

  std::vector<SdkChoice> result;
  std::vector<size_t> depths;

  for (const std::string &prefix : sdkPrefixes(platform)) {
    for (const std::string &name : names) {
      if (!matches(name, prefix) || name.find("Patch") != std::string::npos)
        continue;

      // Follow the links until a directory.
      std::string current = name;

      for (int hops = 0; hops < 16 && !physical.count(current); hops++) {
        auto it = linkTargets.find(current);
        current = it == linkTargets.end() ? std::string() : it->second;

        if (current.empty())
          break;
      }

      if (!physical.count(current))
        continue;

      size_t depth = dots(name, platform);
      size_t i = 0;

      while (i < result.size() && result[i].physical != current)
        i++;

      if (i == result.size()) {
        SdkChoice choice;
        choice.name = name;
        choice.physical = current;
        result.push_back(choice);
        depths.push_back(depth);
      } else if (depth > depths[i]) {
        result[i].name = name;
        depths[i] = depth;
      }
    }
  }

  return result;
}

} // namespace sdk
