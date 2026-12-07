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


#include "project/container.h"

#include <algorithm>
#include <string>
#include <vector>

#include "util/file.h"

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

// Lower case letters first among the same letters: "a" before "A".
bool schemeNameLess(const std::string &a, const std::string &b) {
  std::string lowerA = a;
  std::string lowerB = b;

  for (char &c : lowerA)
    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;

  for (char &c : lowerB)
    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;

  return lowerA != lowerB ? lowerA < lowerB : a > b;
}

// Reads the scheme files of a project or workspace. A project also gets a
// scheme for each target that has no scheme file of its name.
void addSchemes(const std::string &containerPath, const std::string &user,
                const Project *project, Container &container) {
  const std::vector<std::string> files =
      findSchemeFiles(containerPath, user);
  const size_t first = container.schemes.size();

  for (const std::string &file : files) {
    Scheme scheme;
    std::string error;

    if (readScheme(file, scheme, error)) {
      scheme.containerPath = containerPath;
      container.schemes.push_back(scheme);
    }
    else
      container.warnings.push_back(error);
  }

  if (!project)
    return;

  const size_t shared = container.schemes.size();

  for (const Target *target : project->getTargets()) {
    bool found = false;

    for (size_t i = first; i < shared && !found; ++i)
      found = container.schemes[i].name == target->name;

    if (!found)
      container.schemes.push_back(makeTargetScheme(*project, *target));
  }
}

// Names the schemes for -list and sorts them. Schemes of the same name in
// several containers get the name of their project (measured with
// ws-same).
void sortSchemes(Container &container) {
  for (Scheme &scheme : container.schemes) {
    scheme.listName = scheme.name;

    for (const Scheme &other : container.schemes) {
      if (other.name == scheme.name &&
          other.containerPath != scheme.containerPath) {
        std::string project = util::getBaseName(scheme.containerPath);
        project.erase(project.rfind('.'));
        scheme.listName = scheme.name + " (" + project + " project)";
        break;
      }
    }
  }

  std::stable_sort(container.schemes.begin(), container.schemes.end(),
                   [](const Scheme &a, const Scheme &b) {
                     return schemeNameLess(a.listName, b.listName);
                   });
}

// The position of the project of a scheme in the container; the workspace
// comes first.
size_t getContainerIndex(const Container &container, const Scheme &scheme) {
  for (size_t i = 0; i < container.projects.size(); ++i) {
    if (container.projects[i].path == scheme.containerPath)
      return i + 1;
  }

  return 0;
}

} // unnamed namespace

const Scheme *Container::findScheme(const std::string &name,
                                    bool build) const {
  const Scheme *found = nullptr;

  for (const Scheme &scheme : schemes) {
    if (scheme.listName == name)
      return &scheme;

    if (scheme.name == name &&
        (!found || (build && getContainerIndex(*this, scheme) <
                                 getContainerIndex(*this, *found))))
      found = &scheme;
  }

  return found;
}

Scheme makeTargetScheme(const Project &project, const Target &target) {
  Scheme scheme;
  scheme.name = target.name;
  scheme.containerPath = project.path;
  scheme.shared = false;
  scheme.parallelizeBuildables = true;
  scheme.buildImplicitDependencies = true;

  BuildActionEntry entry;

  for (bool &flag : entry.buildFor)
    flag = true;

  entry.buildable.buildableIdentifier = "primary";
  entry.buildable.blueprintIdentifier = target.id;
  entry.buildable.blueprintName = target.name;
  entry.buildable.referencedContainer =
      "container:" + util::getBaseName(project.path);
  scheme.buildActionEntries.push_back(entry);
  scheme.testConfiguration = "Debug";
  scheme.launchConfiguration = "Debug";
  scheme.analyzeConfiguration = "Debug";
  scheme.profileConfiguration = "Release";
  scheme.archiveConfiguration = "Release";
  return scheme;
}

// Reads the projects that the projects of the container reference, and
// the projects that those reference, each once. One that cannot be read is
// a warning.
void addReferencedProjects(Container &container) {
  std::vector<std::string> paths;

  for (const Project &project : container.projects)
    paths.push_back(util::getRealPath(project.path));

  for (size_t i = 0; i < container.projects.size(); ++i) {
    std::vector<std::string> referenced;

    for (const ProjectReference &reference :
         container.projects[i].projectReferences) {
      Location location;

      if (!locate(container.projects[i], reference.projectRef, location))
        continue;

      referenced.push_back(
          location.base.empty()
              ? location.path
              : util::joinPath(container.projects[i].sourceRoot(),
                               location.path));
    }

    for (const std::string &projectPath : referenced) {
      const std::string real = util::getRealPath(projectPath);

      if (std::find(paths.begin(), paths.end(), real) != paths.end())
        continue;

      paths.push_back(real);
      Project project;
      std::string projectError;

      if (!readProject(projectPath, project, projectError)) {
        container.warnings.push_back(projectError);
        continue;
      }

      container.projects.push_back(project);
    }
  }
}

bool openContainer(const std::string &path, const std::string &user,
                   Container &container, std::string &error) {
  container = Container();
  container.path = stripSlashes(path);
  container.isWorkspace = endsWith(container.path, ".xcworkspace");

  if (!container.isWorkspace) {
    Project project;

    if (!readProject(container.path, project, error))
      return false;

    container.warnings = project.warnings;
    container.projects.push_back(project);
    container.ownProjects = 1;
    addReferencedProjects(container);
    addSchemes(container.path, user, &container.projects[0], container);
    sortSchemes(container);
    return true;
  }

  if (!readWorkspace(container.path, container.workspace, error))
    return false;

  container.warnings = container.workspace.warnings;
  addSchemes(container.path, user, nullptr, container);

  for (const std::string &projectPath :
       container.workspace.getProjectPaths()) {
    Project project;
    std::string projectError;

    if (!readProject(projectPath, project, projectError)) {
      container.warnings.push_back(projectError);
      continue;
    }

    container.warnings.insert(container.warnings.end(),
                              project.warnings.begin(),
                              project.warnings.end());
    container.projects.push_back(project);
  }

  container.ownProjects = container.projects.size();
  addReferencedProjects(container);

  for (size_t i = 0; i < container.ownProjects; ++i)
    addSchemes(container.projects[i].path, user, &container.projects[i],
               container);

  sortSchemes(container);
  return true;
}

bool findContainer(const std::string &dir, std::string &path,
                   std::string &error, bool buildMessage, bool *ambiguous,
                   bool projectsOnly) {
  std::vector<std::string> names;
  std::vector<std::string> projects;
  std::vector<std::string> workspaces;

  if (ambiguous)
    *ambiguous = false;

  if (!util::listDirectory(dir, names)) {
    error = "cannot read the directory " + dir;
    return false;
  }

  for (const std::string &name : names) {
    if (endsWith(name, ".xcodeproj"))
      projects.push_back(name);
    else if (endsWith(name, ".xcworkspace") && !projectsOnly)
      workspaces.push_back(name);
  }

  const std::vector<std::string> &found =
      projects.empty() ? workspaces : projects;

  if (found.size() == 1) {
    path = util::joinPath(dir, found[0]);
    return true;
  }

  if (found.empty()) {
    error = "The directory " + dir + " does not contain an Xcode project" +
            (buildMessage ? "." : ", workspace or package.");
    return false;
  }

  // Apple's messages, measured with two projects and two workspaces.
  if (projects.empty())
    error = "The directory " + dir + " contains " +
            std::to_string(found.size()) + " workspaces. Specify the "
            "workspace to use with the -workspace option.";
  else
    error = "The directory " + dir + " contains " +
            std::to_string(found.size()) + " projects, including multiple "
            "projects with the current extension (.xcodeproj). Specify the "
            "project to use with the -project option.";

  if (ambiguous)
    *ambiguous = true;

  return false;
}

} // namespace project
