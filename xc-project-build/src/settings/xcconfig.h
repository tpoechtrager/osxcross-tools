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


#ifndef OSXCROSS_XC_PROJECT_BUILD_SETTINGS_XCCONFIG_H
#define OSXCROSS_XC_PROJECT_BUILD_SETTINGS_XCCONFIG_H

// .xcconfig files: one assignment per line, // comments, and
//
//   #include "other.xcconfig"    an error if the file does not exist
//   #include? "other.xcconfig"   skipped if the file does not exist
//
// An included file is looked for in the directory of the including file, of
// the files that include that one, and of the project. ".xcconfig" may be
// left out. A file that includes itself is skipped with a warning.

#include <string>
#include <vector>

#include "settings/assignment.h"

namespace settings {

struct XCConfig {
  std::string path;
  // In the order of the files, with the assignments of an included file at
  // the place of its #include.
  std::vector<Assignment> assignments;
  // Every file that was read, the file itself first.
  std::vector<std::string> files;
  // Lines that are not understood and includes that are skipped.
  std::vector<std::string> warnings;
  // The lines that are not assignments, comments or includes, trimmed.
  std::vector<std::string> invalidLines;
};

// projectDir may be empty.
bool readXCConfig(const std::string &path, const std::string &projectDir,
                  XCConfig &config, std::string &error);

// The same for the text of the file at path; includes are read from the
// file system, without a project directory.
bool parseXCConfig(const std::string &text, const std::string &path,
                   XCConfig &config, std::string &error);

} // namespace settings

#endif // OSXCROSS_XC_PROJECT_BUILD_SETTINGS_XCCONFIG_H
