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


#include "program/selection.h"

#include <cstdlib>
#include <string>
#include <vector>

#include <sys/utsname.h>

#include "project/workspace.h"
#include "sdk/sdk.h"
#include "util/file.h"

namespace program {
namespace {

const project::Target *findTargetByID(const project::Project &project,
                                      const std::string &id) {
  auto it = project.targetObjects.find(id);
  return it == project.targetObjects.end() ? nullptr : &it->second;
}

// The target that a buildable reference of a scheme names: in the project
// of its container, by ID, else by name.
bool resolveBuildable(const project::Container &container,
                      const project::Scheme &scheme,
                      const project::BuildableReference &buildable,
                      SelectedTarget &selected) {
  const std::string containerDir = util::getDirName(scheme.containerPath);
  const std::string path = project::resolveLocation(
      buildable.referencedContainer, containerDir, containerDir);

  for (const project::Project &project : container.projects) {
    if (util::getRealPath(project.path) != util::getRealPath(path))
      continue;

    const project::Target *target =
        findTargetByID(project, buildable.blueprintIdentifier);

    if (!target)
      target = project.findTarget(buildable.blueprintName);

    if (target) {
      selected.project = &project;
      selected.target = target;
      return true;
    }
  }

  return false;
}

std::string join(const std::vector<std::string> &items) {
  std::string out;

  for (const std::string &item : items)
    out += (out.empty() ? "" : " ") + item;

  return out;
}

} // unnamed namespace

std::string getNativeArch() {
  struct utsname name;

  if (uname(&name) != 0)
    return "x86_64";

  const std::string machine = name.machine;

  if (machine == "aarch64" || machine == "arm64")
    return "arm64";

  if (machine == "amd64")
    return "x86_64";

  return machine;
}

bool selectTargets(const Options &options,
                   const project::Container &container,
                   Selection &selection, std::string &error) {
  selection = Selection();
  build::Request &request = selection.request;
  const char *user = getenv("USER");
  const char *home = getenv("HOME");
  request.user = user ? user : "";
  request.home = home ? home : "";
  request.nativeArch = getNativeArch();

  if (container.isWorkspace)
    request.workspaceDir = util::getDirName(container.path);

  request.configuration = options.configuration;

  if (!options.actions.empty())
    request.action = options.actions.back();

  if (!options.xcconfig.empty())
    request.xcconfig = util::getRealPath(options.xcconfig);

  for (const auto &setting : options.settings)
    selection.commandLineSettings.push_back(setting);

  if (!options.sdk.empty()) {
    sdk::SDK found;
    std::string sdkError;
    const std::string name = sdk::findSDK(options.sdk, found, sdkError)
                                 ? found.canonicalName
                                 : options.sdk;
    selection.commandLineSettings.push_back(std::make_pair("SDKROOT", name));
  }

  if (!options.archs.empty())
    selection.commandLineSettings.push_back(
        std::make_pair("ARCHS", join(options.archs)));

  request.overrides = selection.commandLineSettings;

  // The build finds an SDK that -sdk gives as a path by its path, not by
  // the name that "Build settings from command line" shows.
  if (options.sdk.find('/') != std::string::npos) {
    for (auto &setting : request.overrides) {
      if (setting.first == "SDKROOT")
        setting.second = util::getRealPath(options.sdk);
    }
  }

  if (!options.derivedDataPath.empty()) {
    request.derivedDataPath = options.derivedDataPath[0] == '/'
                                  ? options.derivedDataPath
                                  : util::getRealPath(".") + "/" +
                                        options.derivedDataPath;
  }

  if (!options.scheme.empty()) {
    selection.scheme = container.findScheme(
        options.scheme, !options.showBuildSettings && !options.list);

    if (!selection.scheme) {
      const std::string kind = container.isWorkspace ? "workspace" : "project";
      error = "The " + kind + " named \"" +
              (container.isWorkspace ? container.workspace.name
                                     : container.projects[0].name) +
              "\" does not contain a scheme named \"" + options.scheme +
              "\". The \"-list\" option can be used to find the names of the "
              "schemes in the " + kind + ".";
      return false;
    }

    if (request.configuration.empty())
      request.configuration = selection.scheme->launchConfiguration;

    request.activeArchOnly = true;

    if (request.derivedDataPath.empty())
      request.derivedDataPath =
          util::joinPath(request.home,
                         "Library/Developer/Xcode/DerivedData/" +
                             build::getDerivedDataName(container.path));

    for (const project::BuildableReference *buildable :
         selection.scheme->getBuildables(project::RUN)) {
      SelectedTarget selected;

      if (!resolveBuildable(container, *selection.scheme, *buildable,
                            selected)) {
        error = "The scheme \"" + options.scheme +
                "\" refers to the missing target \"" +
                buildable->blueprintName + "\".";
        return false;
      }

      selection.targets.push_back(selected);
    }

    return true;
  }

  if (container.isWorkspace) {
    error = "If you specify a workspace then you must also specify a "
            "scheme. Use -list to see the schemes in this workspace.";
    return false;
  }

  const project::Project &project = container.projects[0];

  if (options.allTargets) {
    for (const project::Target *target : project.getTargets())
      selection.targets.push_back({&project, target});
  } else if (!options.targets.empty()) {
    for (const std::string &name : options.targets) {
      const project::Target *target = project.findTarget(name);

      if (!target) {
        error = "The project '" + util::getBaseName(project.path) +
                "' does not contain a target named '" + name + "'.";
        return false;
      }

      selection.targets.push_back({&project, target});
    }
  } else if (!project.getTargets().empty()) {
    selection.targets.push_back({&project, project.getTargets()[0]});
  }

  return true;
}

} // namespace program
