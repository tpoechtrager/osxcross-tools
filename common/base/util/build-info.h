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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_BASE_UTIL_BUILD_INFO_H
#define OSXCROSS_COMMON_BASE_UTIL_BUILD_INFO_H

// What --version of the tools prints: the commit and the date of the build.
// common/build-info.mk writes them into a file of each program, which
// registers them. A program without that file (the tests and fuzz targets)
// has no commit and no date.

#include <string>

namespace util {

struct BuildInfo {
  // The full hash, "" if unknown.
  const char *commit;
  // Tracked files had local changes.
  bool modified;
  // YYYY-MM-DD in UTC, "unknown" without build information.
  const char *date;
};

// The text of --version for the program 'name', with a final line feed. It
// starts with "OSXCross", because several tools have the name of Apple's. The
// link to the commit is left out if the commit is unknown.
std::string formatBuildInfo(const std::string &name, const BuildInfo &info);

// The same with the build information of this program.
std::string formatBuildInfo(const std::string &name);

// The commit as --version shows it, "unknown" if it is unknown.
std::string getShortCommit(const BuildInfo &info);

// The same of this program.
std::string getShortCommit();

// Sets the build information of this program. The strings are not copied.
struct BuildInfoRegistration {
  BuildInfoRegistration(const char *commit, bool modified, const char *date);
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_BUILD_INFO_H
