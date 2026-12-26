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

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/lock.h"
#include "settings/table.h"

namespace exec {

// The build directories of a target. The one of the products is left out if
// it is in one of the others. OBJROOT is the last one.
std::vector<std::string> getBuildDirectories(const settings::Table &table);

// Creates a build directory with its parents and marks it. One that exists is
// left alone and gets no mark, even if it is empty, as with Xcode. False with
// a message if it cannot be created, such as through a link to a directory
// that does not exist.
bool makeBuildDirectory(const std::string &path, std::string &error);

// If the directory has the mark. On macOS, that of Xcode counts, too. A
// symbolic link is never marked.
bool isMarkedBuildDirectory(const std::string &path);

// Removes a file, a link or a directory with everything in it, as
// util::removeTree(), but the mark of each directory last, so that a removal
// that failed or was interrupted can be repeated. False with errno set.
bool removeBuildTree(const std::string &path);

// Keeps other builds and cleans out of the OBJROOTs of a build, as long as the
// object exists.
class BuildLock {
public:
  // Does not wait: false with a message if another process has the directory
  // locked. Does nothing if this object has it locked already, or if the
  // directory does not exist.
  bool lock(const std::string &objRoot, std::string &error);

  // If the directory that is there now was locked. True as well on a file
  // system without locks, where nothing keeps other builds out.
  bool holds(const std::string &objRoot) const;

private:
  std::set<std::pair<uint64_t, uint64_t>> locked; // device and inode
  std::vector<std::unique_ptr<platform::DirectoryLock>> locks;
};

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILD_DIRECTORY_H
