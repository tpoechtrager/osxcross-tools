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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_ARCHIVE_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_ARCHIVE_H

// An .xcarchive with one app.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace exporting {

// What the Info.plist and the executable of an app or app extension say.
struct BundleInfo {
  BundleInfo() : macOS(false) {}

  std::string bundleID;
  std::string version;     // CFBundleShortVersionString
  std::string build;       // CFBundleVersion
  std::string executable;  // its path
  std::string sdkPlatform; // "iphoneos", "appletvos", "watchos", "xros" or
                           // "macosx" (also for Mac Catalyst)
  std::vector<std::string> archs;
  bool macOS; // the layout with Contents/
};

// Reads an app or extension: its Info.plist and the platform of every
// architecture of its executable, which must be one and no simulator.
bool readBundle(const std::string &path, BundleInfo &info,
                std::string &error);

struct Archive {
  std::string app;      // the absolute path of the app
  std::string relative; // below Products/, "Applications/X.app"
  std::string team;     // of the archive's Info.plist, may be empty
  std::string scheme;   // or the name of the app
  BundleInfo info;
};

// Opens the archive. The app must be below Products/ without links on the
// way.
bool openArchive(const std::string &path, Archive &archive,
                 std::string &error);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_ARCHIVE_H
