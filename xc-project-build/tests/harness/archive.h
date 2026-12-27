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

#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_ARCHIVE_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_ARCHIVE_H

// Small .xcarchive directories with the Mach-O files of common/.

#include <string>

namespace harness {

// A universal file of an arm64 and an x86_64 file.
std::string combine(const std::string &arm, const std::string &intel);

// Writes the bundle of an app or extension: Info.plist and the executable
// named as the bundle, a copy of the Mach-O fixture `machO`.
void writeBundle(const std::string &path, const std::string &bundleID,
                 const std::string &machO, bool macOS = false);

// Writes the archive ut::tmpDir()/A.xcarchive with the app
// Products/Applications/A.app and returns its path.
std::string writeArchive(const std::string &machO = "arm64-ios",
                         bool macOS = false,
                         const std::string &team = "TEAM123456");

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_ARCHIVE_H
