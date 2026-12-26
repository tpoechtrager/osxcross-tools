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

#ifndef OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_XCFRAMEWORK_H
#define OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_XCFRAMEWORK_H

// The libraries of an XCFramework, as its Info.plist describes them.

#include <string>
#include <vector>

namespace xcframework {

// An entry of AvailableLibraries. The paths are relative to the directory of
// the library, which is named after the identifier.
struct Library {
  std::string identifier;       // "ios-arm64_x86_64-simulator"
  std::string libraryPath;      // "Lib.framework", "libLib.a"
  std::string binaryPath;       // "Lib.framework/Versions/A/Lib"
  std::string headersPath;      // "Headers"; empty without headers
  std::string debugSymbolsPath; // "dSYMs"; empty without
  std::string platform;         // "macos", "ios", "tvos", "watchos", "xros"
  std::string variant;          // "simulator", "maccatalyst" or empty
  std::vector<std::string> archs;
};

// The parts of a path between the slashes.
std::vector<std::string> splitPath(const std::string &path);

} // namespace xcframework

#endif // OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_XCFRAMEWORK_H
