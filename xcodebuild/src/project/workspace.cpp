/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "project/workspace.h"

#include <string>
#include <vector>

#include "common/util/file.h"
#include "xml/xml.h"

namespace project {
namespace {

bool endsWith(const std::string &text, const std::string &suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) ==
             0;
}

std::string stripSlashes(std::string path) {
  while (path.size() > 1 && path[path.size() - 1] == '/')
    path.erase(path.size() - 1);

  return path;
}

std::string joinRelative(const std::string &dir, const std::string &path) {
  if (path.empty())
    return dir;

  if (dir.empty() || path[0] == '/')
    return path;

  return util::joinPath(dir, path);
}

void readItems(const xml::Element &element, const std::string &groupDir,
               const std::string &selfPath, Workspace &workspace,
               std::vector<WorkspaceItem> &items) {
  for (const xml::Element &child : element.children) {
    if (child.name != "FileRef" && child.name != "Group")
      continue;

    WorkspaceItem item;
    item.isGroup = child.name == "Group";
    item.location = child.getAttribute("location");
    item.name = child.getAttribute("name");
    item.path = resolveLocation(item.location, groupDir,
                                workspace.containerDir, selfPath);

    if (item.path.empty() && !item.location.empty())
      workspace.warnings.push_back("cannot resolve the location '" +
                                   item.location + "'");

    if (item.isGroup)
      readItems(child, item.path.empty() ? groupDir : item.path, selfPath,
                workspace, item.children);

    items.push_back(item);
  }
}

void collectProjects(const std::vector<WorkspaceItem> &items,
                     std::vector<std::string> &paths) {
  for (const WorkspaceItem &item : items) {
    if (item.isGroup)
      collectProjects(item.children, paths);
    else if (endsWith(item.path, ".xcodeproj"))
      paths.push_back(item.path);
  }
}

} // unnamed namespace

std::vector<std::string> Workspace::getProjectPaths() const {
  std::vector<std::string> paths;
  collectProjects(items, paths);
  return paths;
}

std::string resolveLocation(const std::string &location,
                            const std::string &groupDir,
                            const std::string &containerDir,
                            const std::string &selfPath) {
  const size_t colon = location.find(':');

  if (colon == std::string::npos)
    return std::string();

  const std::string type = location.substr(0, colon);
  const std::string path = location.substr(colon + 1);

  if (type == "group")
    return joinRelative(groupDir, path);

  if (type == "container")
    return joinRelative(containerDir, path);

  if (type == "absolute")
    return path;

  if (type == "self")
    return selfPath;

  return std::string();
}

bool parseWorkspace(const std::string &text,
                    const std::string &xcworkspacePath, Workspace &workspace,
                    std::string &error) {
  workspace = Workspace();
  xml::Element root;

  if (!xml::parse(text, root, error))
    return false;

  if (root.name != "Workspace") {
    error = "the root element is not <Workspace>";
    return false;
  }

  workspace.path = stripSlashes(xcworkspacePath);
  workspace.name = util::getBaseName(workspace.path);

  if (endsWith(workspace.name, ".xcworkspace"))
    workspace.name.erase(workspace.name.size() - 12);

  workspace.containerDir = util::getDirName(workspace.path);
  std::string selfPath;

  if (endsWith(workspace.containerDir, ".xcodeproj")) {
    selfPath = workspace.containerDir;
    workspace.containerDir = util::getDirName(workspace.containerDir);
  }

  readItems(root, workspace.containerDir, selfPath, workspace,
            workspace.items);
  return true;
}

bool readWorkspace(const std::string &xcworkspacePath, Workspace &workspace,
                   std::string &error) {
  const std::string file =
      util::joinPath(xcworkspacePath, "contents.xcworkspacedata");
  util::Bytes data;

  if (!util::readFile(file, data)) {
    error = "cannot read " + file;
    return false;
  }

  if (!parseWorkspace(util::toString(data), xcworkspacePath, workspace,
                      error)) {
    error = file + ": " + error;
    return false;
  }

  return true;
}

} // namespace project
