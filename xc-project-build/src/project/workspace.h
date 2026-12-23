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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_WORKSPACE_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_WORKSPACE_H

// Workspaces (Foo.xcworkspace/contents.xcworkspacedata):
//
//   <Workspace version = "1.0">
//      <FileRef location = "group:App/App.xcodeproj"></FileRef>
//      <Group location = "container:Libs" name = "Libs">
//         <FileRef location = "group:Lib.xcodeproj"></FileRef>
//      </Group>
//   </Workspace>
//
// A location is "<type>:<path>". The types are group (relative to the
// enclosing group, or to the container at the top), container (relative to
// the directory that holds the workspace), absolute, self (the project
// that a project.xcworkspace is in) and developer (relative to the
// developer directory of Xcode).

#include <string>
#include <vector>

namespace project {

struct WorkspaceItem {
  bool isGroup;
  std::string location; // as written: "group:App/App.xcodeproj"
  std::string name;     // groups
  std::string path;     // the location resolved to a path; empty if it
                        // cannot be resolved (developer:)
  std::vector<WorkspaceItem> children;
};

struct Workspace {
  std::string path; // the .xcworkspace, as given
  std::string name; // its name without ".xcworkspace"
  // The directory that "container:" locations are relative to: the one
  // that holds the .xcworkspace, or for Foo.xcodeproj/project.xcworkspace
  // the one that holds Foo.xcodeproj.
  std::string containerDir;
  std::vector<WorkspaceItem> items;
  // What could not be resolved.
  std::vector<std::string> warnings;

  // The paths of the .xcodeproj files of all items, in document order.
  std::vector<std::string> getProjectPaths() const;
};

// The path without trailing slashes; "/" stays. xcodebuild shows the path
// of a project or workspace without them.
std::string stripSlashes(std::string path);

// Resolves a location of a workspace or a scheme ("container:Foo.xcodeproj")
// against the directory of the enclosing group and the container directory.
// selfPath is what "self:" stands for. Empty if the type is unknown or
// "developer:".
std::string resolveLocation(const std::string &location,
                            const std::string &groupDir,
                            const std::string &containerDir,
                            const std::string &selfPath = std::string());

// Reads Foo.xcworkspace/contents.xcworkspacedata.
bool readWorkspace(const std::string &xcworkspacePath, Workspace &workspace,
                   std::string &error);

// The same for the text of contents.xcworkspacedata; xcworkspacePath gives
// the path, name and containerDir.
bool parseWorkspace(const std::string &text,
                    const std::string &xcworkspacePath, Workspace &workspace,
                    std::string &error);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_WORKSPACE_H
