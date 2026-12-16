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


#include "project/scheme.h"

#include <set>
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

// Schemes write YES and NO.
bool getBool(const xml::Element &element, const char *name, bool fallback) {
  if (!element.hasAttribute(name))
    return fallback;

  return element.getAttribute(name) == "YES";
}

BuildableReference readBuildable(const xml::Element *element) {
  BuildableReference buildable;

  if (!element)
    return buildable;

  buildable.buildableIdentifier = element->getAttribute("BuildableIdentifier");
  buildable.blueprintIdentifier = element->getAttribute("BlueprintIdentifier");
  buildable.buildableName = element->getAttribute("BuildableName");
  buildable.blueprintName = element->getAttribute("BlueprintName");
  buildable.referencedContainer = element->getAttribute("ReferencedContainer");
  return buildable;
}

// <PreActions> or <PostActions>: ExecutionAction elements with an
// ActionContent.
void readExecutionActions(const xml::Element *list,
                          std::vector<ExecutionAction> &actions) {
  if (!list)
    return;

  for (const xml::Element *element : list->getChildren("ExecutionAction")) {
    const xml::Element *content = element->getChild("ActionContent");

    if (!content)
      continue;

    ExecutionAction action;
    action.title = content->getAttribute("title");
    action.scriptText = content->getAttribute("scriptText");
    action.shellToInvoke = content->getAttribute("shellToInvoke");

    if (const xml::Element *environment =
            content->getChild("EnvironmentBuildable"))
      action.environmentBuildable =
          readBuildable(environment->getChild("BuildableReference"));

    actions.push_back(action);
  }
}

std::string getConfiguration(const xml::Element &root, const char *action) {
  const xml::Element *element = root.getChild(action);
  return element ? element->getAttribute("buildConfiguration")
                 : std::string();
}

void listSchemes(const std::string &dir, std::vector<std::string> &names) {
  std::vector<std::string> entries;

  if (!util::listDirectory(dir, entries))
    return;

  for (const std::string &entry : entries) {
    if (endsWith(entry, ".xcscheme"))
      names.push_back(entry);
  }
}

} // unnamed namespace

std::vector<const BuildableReference *>
Scheme::getBuildables(SchemeAction action) const {
  std::vector<const BuildableReference *> list;

  for (const BuildActionEntry &entry : buildActionEntries) {
    if (entry.buildFor[action])
      list.push_back(&entry.buildable);
  }

  return list;
}

bool parseScheme(const std::string &text, const std::string &path,
                 Scheme &scheme, std::string &error) {
  scheme = Scheme();
  xml::Element root;

  if (!xml::parse(text, root, error))
    return false;

  if (root.name != "Scheme") {
    error = "the root element is not <Scheme>";
    return false;
  }

  scheme.path = path;
  scheme.name = util::getBaseName(path);

  if (endsWith(scheme.name, ".xcscheme"))
    scheme.name.erase(scheme.name.size() - 9);

  scheme.shared = path.find("/xcshareddata/") != std::string::npos;
  scheme.lastUpgradeVersion = root.getAttribute("LastUpgradeVersion");
  scheme.version = root.getAttribute("version");
  scheme.parallelizeBuildables = false;
  scheme.buildImplicitDependencies = false;

  if (const xml::Element *build = root.getChild("BuildAction")) {
    scheme.parallelizeBuildables = getBool(*build, "parallelizeBuildables",
                                           false);
    scheme.buildImplicitDependencies =
        getBool(*build, "buildImplicitDependencies", false);
    readExecutionActions(build->getChild("PreActions"), scheme.preActions);
    readExecutionActions(build->getChild("PostActions"), scheme.postActions);

    if (const xml::Element *entries = build->getChild("BuildActionEntries")) {
      for (const xml::Element *element :
           entries->getChildren("BuildActionEntry")) {
        static const char *const Attributes[] = {
            "buildForTesting", "buildForRunning", "buildForProfiling",
            "buildForArchiving", "buildForAnalyzing"};
        BuildActionEntry entry;

        for (int i = 0; i < 5; ++i)
          entry.buildFor[i] = getBool(*element, Attributes[i], false);

        entry.buildable =
            readBuildable(element->getChild("BuildableReference"));
        scheme.buildActionEntries.push_back(entry);
      }
    }
  }

  scheme.testConfiguration = getConfiguration(root, "TestAction");
  scheme.launchConfiguration = getConfiguration(root, "LaunchAction");
  scheme.profileConfiguration = getConfiguration(root, "ProfileAction");
  scheme.analyzeConfiguration = getConfiguration(root, "AnalyzeAction");
  scheme.archiveConfiguration = getConfiguration(root, "ArchiveAction");

  if (const xml::Element *test = root.getChild("TestAction")) {
    if (const xml::Element *testables = test->getChild("Testables")) {
      for (const xml::Element *element :
           testables->getChildren("TestableReference"))
        scheme.testables.push_back(
            readBuildable(element->getChild("BuildableReference")));
    }
  }

  if (const xml::Element *launch = root.getChild("LaunchAction")) {
    if (const xml::Element *runnable =
            launch->getChild("BuildableProductRunnable"))
      scheme.runnable =
          readBuildable(runnable->getChild("BuildableReference"));
  }

  return true;
}

bool readScheme(const std::string &path, Scheme &scheme, std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = "cannot read " + path;
    return false;
  }

  if (!parseScheme(util::toString(data), path, scheme, error)) {
    error = path + ": " + error;
    return false;
  }

  return true;
}

std::vector<std::string> findSchemeFiles(const std::string &containerPath,
                                         const std::string &user) {
  const std::string sharedDir =
      util::joinPath(containerPath, "xcshareddata/xcschemes");
  const std::string userDir = util::joinPath(
      containerPath, "xcuserdata/" + user + ".xcuserdatad/xcschemes");
  std::vector<std::string> shared;
  std::vector<std::string> own;
  std::vector<std::string> paths;
  std::set<std::string> names;

  listSchemes(sharedDir, shared);

  for (const std::string &name : shared) {
    paths.push_back(util::joinPath(sharedDir, name));
    names.insert(name);
  }

  if (!user.empty())
    listSchemes(userDir, own);

  for (const std::string &name : own) {
    if (!names.count(name))
      paths.push_back(util::joinPath(userDir, name));
  }

  return paths;
}

} // namespace project
