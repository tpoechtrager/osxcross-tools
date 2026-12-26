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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILD_DIRECTORY_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILD_DIRECTORY_H

// The build directories (SYMROOT, OBJROOT and that of the products), and the
// mark that tells clean which of them it may delete.
//
// Xcode marks the directories that it creates with the extended attribute
// com.apple.xcode.CreatedByBuildSystem, and clean refuses all others (measured
// with Xcode 27.3). OpenBSD and some file systems have no attributes, so the
// mark is a file here:
//
//   <directory>/.xc-project-build-directory
//
//   Created by xc-project-build, which deletes this directory with clean.
//   <device> <inode>
//   <path>
//
// A copy of the directory has another inode and path and does not count as
// marked, but a directory that was renamed or restored in its place does.

#include <string>
#include <vector>

#include "settings/table.h"

namespace exec {

// The build directories of a target. The one of the products is left out if
// it is in one of the others. OBJROOT is the last one.
std::vector<std::string> getBuildDirectories(const settings::Table &table);

// Creates a build directory with its parents and marks it. One that exists is
// left alone and gets no mark, even if it is empty, as with Xcode. False with
// a message if it cannot be created.
bool makeBuildDirectory(const std::string &path, std::string &error);

// If the directory has the mark. On macOS, that of Xcode counts, too. A
// symbolic link is never marked.
bool isMarkedBuildDirectory(const std::string &path);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILD_DIRECTORY_H
