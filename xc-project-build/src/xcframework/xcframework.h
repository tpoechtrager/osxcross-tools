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

// The Info.plist of an XCFramework and the choice of its library for a
// build.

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

struct XCFramework {
  std::vector<Library> libraries;
};

// The parts of a path between the slashes.
std::vector<std::string> splitPath(const std::string &path);

// Reads the Info.plist in the directory. False with a message that names the
// XCFramework.
bool read(const std::string &dir, XCFramework &framework, std::string &error);

// The platform and variant of the XCFramework for PLATFORM_NAME and
// LLVM_TARGET_TRIPLE_SUFFIX; false for a platform that has none.
bool getPlatform(const std::string &platformName,
                 const std::string &tripleSuffix, std::string &platform,
                 std::string &variant);

// The library for the platform and variant, which Xcode takes even if it
// lacks an architecture of the build. False with a message as Xcode's.
bool select(const XCFramework &framework, const std::string &name,
            const std::string &platform, const std::string &variant,
            Library &library, std::string &error);

// A file that a build copies out of an XCFramework.
struct File {
  std::string from;
  std::string to;
};

// The names in a directory that may be missing: none then. False with a
// message if a directory cannot be listed.
bool listOptionalDirectory(const std::string &dir,
                           std::vector<std::string> &names, std::string &error);

// The files of the chosen library in dir that a build puts into the directory
// of the products: the library or framework, the Swift modules next to a
// library, the headers below include/ and the debug symbols. False with a
// message if they cannot be listed.
bool getFiles(const std::string &dir, const Library &library,
              const std::string &products, std::vector<File> &files,
              std::string &error);

// Copies these files for the library with this identifier, as the step
// builtin-process-xcframework of a build does. What is there is replaced.
bool process(const std::string &dir, const std::string &identifier,
             const std::string &products, std::string &error);

} // namespace xcframework

#endif // OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_XCFRAMEWORK_H
