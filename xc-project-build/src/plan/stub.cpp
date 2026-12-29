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

#include "plan/stub.h"

#include <algorithm>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/base/util/file.h"

namespace plan {
namespace {

uint32_t getMachOPlatform(const std::string &platform) {
  return platform == "iphoneos"          ? macho::PlatformIOS
         : platform == "iphonesimulator" ? macho::PlatformIOSSimulator
         : platform == "watchos"         ? macho::PlatformWatchOS
         : platform == "watchsimulator"  ? macho::PlatformWatchOSSimulator
                                         : 0;
}

} // unnamed namespace

bool readStubProgram(const settings::Table &table, const std::string &setting,
                     const std::vector<std::string> &archs, std::string &path,
                     bool &extract, std::string &error) {
  path = table.get(setting);

  if (path.empty() || !util::isRegularFile(path)) {
    error = "the program '" + path + "' for the product does not exist. " +
            setting +
            " names it; Xcode has it in the platform's folder or the SDK "
            "(Library/Application Support).";
    return false;
  }

  util::Bytes data;
  macho::Container container;
  std::string reason;

  if (!util::readFile(path, data) ||
      !macho::parseContainer(data, container, reason)) {
    error = "'" + path + "' (" + setting + ") is not a Mach-O file: " + reason;
    return false;
  }

  const uint32_t platform = getMachOPlatform(table.get("PLATFORM_NAME"));
  std::vector<std::string> found;

  for (const macho::Slice &slice : container.slices) {
    const std::string arch =
        macho::getArchName(slice.cpuType, slice.cpuSubtype);

    if (std::find(archs.begin(), archs.end(), arch) == archs.end())
      continue;

    macho::Image image;

    if (!macho::parseImage(data.data() + slice.offset,
                           static_cast<size_t>(slice.size), image, reason)) {
      error = "'" + path + "' (" + setting + "): " + reason;
      return false;
    }

    const std::vector<uint32_t> platforms = macho::getTargetPlatforms(image);

    if (platform && !platforms.empty() &&
        std::find(platforms.begin(), platforms.end(), platform) ==
            platforms.end()) {
      error = "'" + path + "' (" + setting + ") is for " +
              macho::getPlatformName(platforms[0]) + ", not for " +
              macho::getPlatformName(platform);
      return false;
    }

    found.push_back(arch);
  }

  for (const std::string &arch : archs) {
    if (std::find(found.begin(), found.end(), arch) == found.end()) {
      error = "'" + path + "' (" + setting + ") has no architecture " + arch;
      return false;
    }
  }

  extract = container.slices.size() > found.size();
  return true;
}

} // namespace plan
