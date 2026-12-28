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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_SOURCE_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_SOURCE_H

// The action installsrc: copies the folder of the project to SRCROOT, which
// only the command line can set, as Xcode's xcodebuild does.

#include <ostream>
#include <string>

namespace exec {

// Copies the folder of 'project' (the .xcodeproj) into 'destination', which
// is created with its parents. Left out are .git, .hg, .svn, CVS, .DS_Store
// and files whose names start with "._". Files keep their modes and
// modification times, and links stay links. What is at the destination is
// replaced, and other files there remain. A file that is no file, folder or
// link is named on 'err' and left out. False with the reason in 'error', also
// for a destination inside the project folder.
bool installSource(const std::string &project, const std::string &destination,
                   std::ostream &err, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_SOURCE_H
