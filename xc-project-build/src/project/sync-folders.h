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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_SYNC_FOLDERS_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_SYNC_FOLDERS_H

// Synchronized folders (Xcode 16, objectVersion 77): a
// PBXFileSystemSynchronizedRootGroup is a folder on disk whose files belong
// to the targets that name it, without being listed in the project.
//
// resolveSyncFolders() turns each folder into ordinary objects: file
// references and groups below the root group, and build files in the build
// phases of the targets, so that the rest of xc-project-build needs no special
// case. The rules are those that Apple's xcodebuild showed in the PIF of
// the project (measured with Xcode 26.6); where a rule is derived from few
// samples, the code says so.
//
// The IDs of the new objects are paths and cannot be Xcode IDs:
// "<root group>/<path>" for references and
// "<target>/<root group>/<path>" for build files.

#include <string>

#include "project/project.h"

namespace project {

// The file type of a file from its name: the last extension (the case
// matters only for ".C" and ".H"), "text" for other and no extensions,
// "sourcecode.make" for Makefile. Package folders (".xcassets", ".bundle",
// ...) have their types, too.
std::string getFileTypeByName(const std::string &name);

// Compares two names in the order in which Xcode sorts the children of a
// synchronized folder: negative, zero or positive. See the comment in
// sync-folders.cpp for the rule.
int compareSyncNames(const std::string &a, const std::string &b);

// Reads the folders of all synchronized root groups of the project from
// disk and adds their files to the groups and the build phases. Problems go
// to project.warnings. Call it once, after parseProject().
void resolveSyncFolders(Project &project);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_SYNC_FOLDERS_H
