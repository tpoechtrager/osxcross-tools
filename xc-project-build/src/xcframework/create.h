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

#ifndef OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_CREATE_H
#define OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_CREATE_H

// xcodebuild -create-xcframework.

#include <string>
#include <vector>

namespace xcframework {

// Runs the command with the arguments after the program name, one of which
// is -create-xcframework. Writes the messages of Apple's xcodebuild and
// returns its exit status: 0 or 70.
int runCreate(const std::vector<std::string> &args);

} // namespace xcframework

#endif // OSXCROSS_XC_PROJECT_BUILD_XCFRAMEWORK_CREATE_H
