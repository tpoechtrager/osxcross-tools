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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_CONTAINER_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_CONTAINER_H

// What -project or -workspace opens: a project, or a workspace with its
// projects, and the schemes of both.

#include <string>
#include <vector>

#include "project/project.h"
#include "project/scheme.h"
#include "project/workspace.h"

namespace project {

struct Container {
  Container() : isWorkspace(false), ownProjects(0) {}

  std::string path; // the .xcodeproj or .xcworkspace
  bool isWorkspace;
  Workspace workspace;
  // The project, or the projects of the workspace in its order, followed
  // by the projects that these reference (projectReferences), as Xcode
  // opens them for their targets. Only the first ownProjects are those of
  // the container itself.
  std::vector<Project> projects;
  size_t ownProjects;
  // The schemes of the workspace and of its projects, or of the project,
  // sorted by their listName without regard to case, lower case first
  // ("a A b B"). Each target of a project that no scheme file has gets a
  // scheme, as Xcode creates them. A program or app also gets one if scheme
  // files only build or test it.
  std::vector<Scheme> schemes;
  // Warnings of the workspace and the projects, and projects of the
  // workspace that cannot be read.
  std::vector<std::string> warnings;

  // The scheme of that listName, else one of that name, or nullptr. Of
  // several schemes with the name, Apple's xcodebuild shows the settings
  // of the first in the list (Common of P1 in ws-same), but builds that
  // of the project that the workspace lists first (P2); 'build' selects
  // the second. Which rule Apple follows is not known beyond this case.
  const Scheme *findScheme(const std::string &name, bool build) const;
};

// The scheme that Xcode creates for a target of a project, with the project
// as its container: the target for all actions, Debug for testing, running
// and analyzing, Release for profiling and archiving.
Scheme makeTargetScheme(const Project &project, const Target &target);

// Opens a .xcodeproj or .xcworkspace. user selects the schemes in
// xcuserdata. False with a message if the project or the workspace cannot
// be read.
bool openContainer(const std::string &path, const std::string &user,
                   Container &container, std::string &error);

// The project or workspace that xc-project-build uses in a directory without
// -project and -workspace: the only .xcodeproj, else the only
// .xcworkspace. False with a message if there is none or more than one;
// 'ambiguous' (if given) tells the second case. Apple's message for a
// directory without either names only projects for a build
// (buildMessage). A build without -scheme does not look for workspaces
// (projectsOnly).
bool findContainer(const std::string &dir, std::string &path,
                   std::string &error, bool buildMessage = false,
                   bool *ambiguous = nullptr, bool projectsOnly = false);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_CONTAINER_H
