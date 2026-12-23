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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XC_PROJECT_BUILD_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XC_PROJECT_BUILD_H

// The xc-project-build program: reads the command line, opens the project or
// workspace and runs what the options ask for.

namespace program {

// Exit codes as Apple's xcodebuild returns them.
enum ExitCode {
  SUCCEEDED = 0,
  USAGE_ERROR = 64, // an invalid command line
  FAILED = 65,      // a failed build or an unreadable project
  NO_INPUT = 66,    // no project or workspace
  SOFTWARE_ERROR = 70, // a build without a destination
  CONFIG_ERROR = 78 // several projects in the directory
};

int run(int argc, char **argv);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XC_PROJECT_BUILD_H
