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


#include "project/container.h"

#include <algorithm>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace project {
namespace {

// Lower case letters first among the same letters: "a" before "A".
bool schemeNameLess(const std::string &a, const std::string &b) {
  const std::string lowerA = util::asciiLower(a);
  const std::string lowerB = util::asciiLower(b);

  return lowerA != lowerB ? lowerA < lowerB : a > b;
}

// Whether a reference of the scheme names the target. The ID of another
// target wins over the name, and an unknown ID leaves the name.
bool refersTo(const Scheme &scheme, const BuildableReference &buildable,
              const Project &project, const Target &target) {
  if (buildable.blueprintIdentifier != target.id) {
    if (buildable.blueprintName != target.name)
      return false;

    for (const Target *other : project.getTargets()) {
      if (other->id == buildable.blueprintIdentifier)
        return false;
    }
  }

  const std::string dir = util::getDirName(scheme.containerPath);

  return util::getRealPath(resolveLocation(buildable.referencedContainer, dir,
                                           dir)) ==
         util::getRealPath(project.path);
}

// Whether the target has a product that can be run.
bool isRunnable(const Target &target) {
  static const char *const Types[] = {
      "com.apple.product-type.application",
      "com.apple.product-type.application.on-demand-install-capable",
      "com.apple.product-type.application.watchapp2",
      "com.apple.product-type.tool"};

  return !target.productReference.empty() &&
         std::find(Types, Types + 4, target.productType) != Types + 4;
}

// Whether a scheme file has the target: a scheme that runs or profiles it,
// and for a target that cannot be run also one that builds or tests it. A
// build entry without any of its five flags and a MacroExpansion do not count
// (measured with Xcode 27.3).
bool isInScheme(const std::vector<Scheme> &schemes, const Project &project,
                const Target &target) {
  const bool runnable = isRunnable(target);

  for (const Scheme &scheme : schemes) {
    if (refersTo(scheme, scheme.runnable, project, target) ||
        refersTo(scheme, scheme.profileRunnable, project, target))
      return true;

    if (runnable)
      continue;

    for (const BuildActionEntry &entry : scheme.buildActionEntries) {
      if (std::find(entry.buildFor, entry.buildFor + 5, true) !=
              entry.buildFor + 5 &&
          refersTo(scheme, entry.buildable, project, target))
        return true;
    }

    for (const BuildableReference &testable : scheme.testables) {
      if (refersTo(scheme, testable, project, target))
        return true;
    }
  }

  return false;
}

bool isTestBundle(const Target &target) {
  return target.productType == "com.apple.product-type.bundle.unit-test" ||
         target.productType == "com.apple.product-type.bundle.ui-testing";
}

// The TEST_HOST that the configurations of the target itself set, or "".
std::string getTestHost(const Project &project, const Target &target) {
  auto list = project.configurationLists.find(target.buildConfigurationList);

  if (list == project.configurationLists.end())
    return std::string();

  for (const std::string &id : list->second.configurations) {
    auto configuration = project.buildConfigurations.find(id);

    if (configuration == project.buildConfigurations.end())
      continue;

    const std::string &host =
        configuration->second.buildSettings["TEST_HOST"].string;

    if (!host.empty())
      return host;
  }

  return std::string();
}

// Whether a PBXTargetDependency of the target names the other one, or with
// a null pointer any target that is not a test bundle.
bool dependsOn(const Project &project, const Target &target,
               const Target *other) {
  for (const std::string &id : target.dependencies) {
    auto dependency = project.targetDependencies.find(id);

    if (dependency == project.targetDependencies.end())
      continue;

    if (other) {
      if (dependency->second.target == other->id)
        return true;

      continue;
    }

    bool test = false;

    for (const Target *named : project.getTargets()) {
      if (named->id == dependency->second.target)
        test = isTestBundle(*named);
    }

    if (!test)
      return true;
  }

  return false;
}

// The unit test bundles that the scheme of an app tests: those that name it
// in TEST_HOST and depend on it (measured with Xcode 27.3).
std::vector<Testable> getHostedTests(const Project &project,
                                     const Target &app) {
  std::vector<Testable> tests;
  auto product = project.fileReferences.find(app.productReference);

  if (product == project.fileReferences.end())
    return tests;

  const std::string name = util::getBaseName(product->second.path);

  for (const Target *target : project.getTargets()) {
    if (target->productType !=
            "com.apple.product-type.bundle.unit-test" ||
        ("/" + getTestHost(project, *target)).find("/" + name + "/") ==
            std::string::npos ||
        !dependsOn(project, *target, &app))
      continue;

    Testable testable;
    testable.buildableIdentifier = "primary";
    testable.blueprintIdentifier = target->id;
    testable.blueprintName = target->name;
    testable.referencedContainer =
        "container:" + util::getBaseName(project.path);
    tests.push_back(testable);
  }

  return tests;
}

// Reads the scheme files of a project or workspace.
void addSchemes(const std::string &containerPath, const std::string &user,
                Container &container) {
  const std::vector<std::string> files =
      findSchemeFiles(containerPath, user);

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
}

// Adds the schemes that Xcode creates for the targets of the container's own
// projects. All scheme files have to be read before. The names of the scheme
// files do not matter, so -list can show a name twice.
void addTargetSchemes(Container &container) {
  const std::vector<Scheme> files = container.schemes;

  for (size_t i = 0; i < container.ownProjects; ++i) {
    const Project &project = container.projects[i];

    for (const Target *target : project.getTargets()) {
      // Xcode 27.3 makes no scheme for these apps without code.
      if (!isInScheme(files, project, *target) &&
          target->productType !=
              "com.apple.product-type.application.messages" &&
          target->productType !=
              "com.apple.product-type.application.watchapp2-container")
        container.schemes.push_back(makeTargetScheme(project, *target));
    }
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

// Whether a Copy Files phase of the target embeds the product of the other
// as a watch app or as the extension of an iMessage app.
bool carries(const Project &project, const Target &target,
             const Target &content) {
  const bool messages =
      target.productType ==
          "com.apple.product-type.application.messages" &&
      content.productType == "com.apple.product-type.app-extension.messages";

  for (const std::string &id : target.buildPhases) {
    const auto phase = project.buildPhases.find(id);

    if (phase == project.buildPhases.end() ||
        phase->second.type != COPY_FILES ||
        !(messages || util::endsWith(phase->second.dstPath, "/Watch")))
      continue;

    for (const std::string &fileID : phase->second.files) {
      const auto file = project.buildFiles.find(fileID);

      if (file != project.buildFiles.end() &&
          file->second.fileRef == content.productReference)
        return true;
    }
  }

  return false;
}

BuildActionEntry makeTargetEntry(const Project &project,
                                 const Target &target) {
  BuildActionEntry entry;

  for (bool &flag : entry.buildFor)
    flag = true;

  entry.buildable.buildableIdentifier = "primary";
  entry.buildable.blueprintIdentifier = target.id;
  entry.buildable.blueprintName = target.name;
  entry.buildable.referencedContainer =
      "container:" + util::getBaseName(project.path);
  return entry;
}

Scheme makeTargetScheme(const Project &project, const Target &target) {
  Scheme scheme;
  scheme.name = target.name;
  scheme.containerPath = project.path;
  scheme.shared = false;
  scheme.parallelizeBuildables = true;
  scheme.buildImplicitDependencies = true;

  const BuildActionEntry entry = makeTargetEntry(project, target);
  scheme.buildActionEntries.push_back(entry);

  // The scheme of a watch app also builds the iOS app that carries it, and
  // that of an iMessage extension its app, as in Xcode 27.3.
  for (const Target *other : project.getTargets()) {
    if (!target.productReference.empty() &&
        carries(project, *other, target))
      scheme.buildActionEntries.push_back(makeTargetEntry(project, *other));
  }

  // A test bundle tests itself, an app the unit tests that it hosts. -list
  // leaves out the schemes of test bundles that belong to another target.
  if (isTestBundle(target)) {
    Testable testable;
    static_cast<BuildableReference &>(testable) = entry.buildable;
    scheme.testables.push_back(testable);
    scheme.hidden = !getTestHost(project, target).empty() ||
                    dependsOn(project, target, nullptr);
  } else {
    scheme.testables = getHostedTests(project, target);
  }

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

      referenced.push_back(platform::getAbsolutePath(
          location.base.empty()
              ? location.path
              : util::joinPath(container.projects[i].sourceRoot(),
                               location.path)));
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
  // Xcode drops "." and ".." of the path before it uses it.
  container.path = platform::getAbsolutePath(stripSlashes(path));
  container.isWorkspace = util::endsWith(container.path, ".xcworkspace");

  if (!container.isWorkspace) {
    Project project;

    if (!readProject(container.path, project, error))
      return false;

    container.warnings = project.warnings;
    container.projects.push_back(project);
    container.ownProjects = 1;
    addReferencedProjects(container);
    addSchemes(container.path, user, container);
    addTargetSchemes(container);
    sortSchemes(container);
    return true;
  }

  if (!readWorkspace(container.path, container.workspace, error))
    return false;

  container.warnings = container.workspace.warnings;
  addSchemes(container.path, user, container);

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
    addSchemes(container.projects[i].path, user, container);

  addTargetSchemes(container);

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
    if (util::endsWith(name, ".xcodeproj"))
      projects.push_back(name);
    else if (util::endsWith(name, ".xcworkspace") && !projectsOnly)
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
