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

#include "exporting/archive.h"

#include <algorithm>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exporting {

namespace {

bool readPlist(const std::string &path, plist::Value &value) {
  util::Bytes data;
  return util::readFile(path, data) &&
         plist::parse(util::toString(data), value) && value.isDict();
}

// "iphoneos" and so on for a platform of a load command, empty for a
// simulator and others.
std::string getSDKPlatform(uint32_t platform) {
  switch (platform) {
  case macho::PlatformMacOS:
  case macho::PlatformMacCatalyst:
    return "macosx";
  case macho::PlatformIOS:
    return "iphoneos";
  case macho::PlatformTVOS:
    return "appletvos";
  case macho::PlatformWatchOS:
    return "watchos";
  case macho::PlatformVisionOS:
    return "xros";
  default:
    return std::string();
  }
}

bool readExecutable(const std::string &path, BundleInfo &info,
                    std::string &error) {
  util::Bytes data;
  macho::Container container;

  if (!util::readFile(path, data) ||
      !macho::parseContainer(data, container, error)) {
    error = path + ": not a Mach-O file";
    return false;
  }

  for (const macho::Slice &slice : container.slices) {
    macho::Image image;

    if (!macho::parseImage(data.data() + slice.offset,
                           static_cast<size_t>(slice.size), image, error)) {
      error = path + ": " + error;
      return false;
    }

    const std::string platform = getSDKPlatform(image.getPlatform());

    if (platform.empty() ||
        (!info.sdkPlatform.empty() && info.sdkPlatform != platform)) {
      error = path + ": built for " +
              macho::getPlatformName(image.getPlatform()) +
              ", which cannot be exported";
      return false;
    }

    info.sdkPlatform = platform;
    info.archs.push_back(
        macho::getArchName(image.cpuType, image.cpuSubtype));
  }

  return true;
}

// A name that stays in its directory.
bool isPlainName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string::npos;
}

} // unnamed namespace

bool readBundle(const std::string &path, BundleInfo &info,
                std::string &error) {
  info = BundleInfo();
  const std::string contents = util::joinPath(path, "Contents");
  info.macOS = util::isDirectory(contents);
  plist::Value plist;
  const std::string file =
      util::joinPath(info.macOS ? contents : path, "Info.plist");

  if (!readPlist(file, plist)) {
    error = file + ": not a property list";
    return false;
  }

  info.bundleID = plist["CFBundleIdentifier"].string;
  info.version = plist["CFBundleShortVersionString"].string;
  info.build = plist["CFBundleVersion"].string;
  const std::string name = plist["CFBundleExecutable"].string;

  if (info.bundleID.empty() || !isPlainName(name)) {
    error = file + ": CFBundleIdentifier or CFBundleExecutable is missing";
    return false;
  }

  info.executable = util::joinPath(
      info.macOS ? util::joinPath(contents, "MacOS") : path, name);
  return readExecutable(info.executable, info, error);
}

bool openArchive(const std::string &path, Archive &archive,
                 std::string &error) {
  archive = Archive();

  if (!util::isDirectory(path)) {
    error = "archive not found at path '" + path + "'";
    return false;
  }

  const std::string malformed = "archive at path '" + path + "' is malformed";
  plist::Value info;

  if (!readPlist(util::joinPath(path, "Info.plist"), info)) {
    error = malformed;
    return false;
  }

  const plist::Value &properties = info["ApplicationProperties"];
  archive.relative = properties["ApplicationPath"].string;
  archive.team = properties["Team"].string;
  archive.scheme = info["SchemeName"].string;

  // The path must lead to a directory below Products/ without links.
  std::string directory = util::joinPath(path, "Products");
  size_t start = 0;
  bool valid = !archive.relative.empty() &&
               util::endsWith(archive.relative, ".app");

  while (valid && start <= archive.relative.size()) {
    const size_t end =
        std::min(archive.relative.find('/', start), archive.relative.size());
    const std::string part = archive.relative.substr(start, end - start);
    directory = util::joinPath(directory, part);
    valid = isPlainName(part) && !util::isSymlink(directory) &&
            util::isDirectory(directory);
    start = end + 1;
  }

  if (!valid) {
    error = malformed + ": it has no app";
    return false;
  }

  archive.app = util::getRealPath(directory);

  if (!readBundle(archive.app, archive.info, error)) {
    error = malformed + ": " + error;
    return false;
  }

  if (archive.scheme.empty()) {
    archive.scheme = util::getBaseName(archive.app);
    archive.scheme.resize(archive.scheme.size() - 4);
  }

  return true;
}

} // namespace exporting
