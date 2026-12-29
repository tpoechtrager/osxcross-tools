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


#include "project/scheme.h"

#include <set>
#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "project/xml.h"

namespace project {
namespace {

// Schemes write YES and NO.
bool getBool(const xml::Element &element, const char *name, bool fallback) {
  std::string value;

  if (!element.attribute(name, value))
    return fallback;

  return value == "YES";
}

BuildableReference readBuildable(const xml::Element *element) {
  BuildableReference buildable;

  if (!element)
    return buildable;

  element->attribute("BuildableIdentifier", buildable.buildableIdentifier);
  element->attribute("BlueprintIdentifier", buildable.blueprintIdentifier);
  element->attribute("BuildableName", buildable.buildableName);
  element->attribute("BlueprintName", buildable.blueprintName);
  element->attribute("ReferencedContainer", buildable.referencedContainer);
  return buildable;
}

// <PreActions> or <PostActions>: ExecutionAction elements with an
// ActionContent.
void readExecutionActions(const xml::Element *list,
                          std::vector<ExecutionAction> &actions) {
  if (!list)
    return;

  for (const xml::Element *element : list->findChildren("ExecutionAction")) {
    const xml::Element *content = element->findChild("ActionContent");

    if (!content)
      continue;

    ExecutionAction action;
    content->attribute("title", action.title);
    content->attribute("scriptText", action.scriptText);
    content->attribute("shellToInvoke", action.shellToInvoke);

    if (const xml::Element *environment =
            content->findChild("EnvironmentBuildable"))
      action.environmentBuildable =
          readBuildable(environment->findChild("BuildableReference"));

    actions.push_back(action);
  }
}

std::string getConfiguration(const xml::Element &root, const char *action) {
  const xml::Element *element = root.findChild(action);
  std::string configuration;

  if (element)
    element->attribute("buildConfiguration", configuration);

  return configuration;
}

void listSchemes(const std::string &dir, std::vector<std::string> &names) {
  std::vector<std::string> entries;

  if (!util::listDirectory(dir, entries))
    return;

  for (const std::string &entry : entries) {
    if (util::endsWith(entry, ".xcscheme"))
      names.push_back(entry);
  }
}

std::vector<std::string> readTestIdentifiers(const xml::Element *list) {
  std::vector<std::string> identifiers;

  if (list) {
    for (const xml::Element *element : list->findChildren("Test")) {
      std::string identifier;

      if (element->attribute("Identifier", identifier))
        identifiers.push_back(identifier);
    }
  }

  return identifiers;
}

Testable readTestable(const xml::Element &element) {
  Testable testable;
  static_cast<BuildableReference &>(testable) =
      readBuildable(element.findChild("BuildableReference"));
  testable.skipped = getBool(element, "skipped", false);

  if (getBool(element, "useTestSelectionWhitelist", false))
    testable.selectedTests =
        readTestIdentifiers(element.findChild("SelectedTests"));
  else
    testable.skippedTests =
        readTestIdentifiers(element.findChild("SkippedTests"));

  return testable;
}

// The enabled <CommandLineArgument> and <EnvironmentVariable> entries of an
// action.
void readArguments(const xml::Element &action, Scheme &scheme) {
  if (const xml::Element *list = action.findChild("CommandLineArguments")) {
    for (const xml::Element *element :
         list->findChildren("CommandLineArgument")) {
      std::string argument;

      if (getBool(*element, "isEnabled", false) &&
          element->attribute("argument", argument))
        scheme.testArguments.push_back(argument);
    }
  }

  if (const xml::Element *list = action.findChild("EnvironmentVariables")) {
    for (const xml::Element *element :
         list->findChildren("EnvironmentVariable")) {
      std::string key;
      std::string value;

      if (getBool(*element, "isEnabled", false) &&
          element->attribute("key", key)) {
        element->attribute("value", value);
        scheme.testEnvironment.push_back({key, value});
      }
    }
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

  if (!readXml(text, root, error))
    return false;

  if (root.name != "Scheme") {
    error = "the root element is not <Scheme>";
    return false;
  }

  scheme.path = path;
  scheme.name = util::getBaseName(path);

  if (util::endsWith(scheme.name, ".xcscheme"))
    scheme.name.erase(scheme.name.size() - 9);

  scheme.shared = path.find("/xcshareddata/") != std::string::npos;
  root.attribute("LastUpgradeVersion", scheme.lastUpgradeVersion);
  root.attribute("version", scheme.version);
  scheme.parallelizeBuildables = false;
  scheme.buildImplicitDependencies = false;

  if (const xml::Element *build = root.findChild("BuildAction")) {
    scheme.parallelizeBuildables = getBool(*build, "parallelizeBuildables",
                                           false);
    scheme.buildImplicitDependencies =
        getBool(*build, "buildImplicitDependencies", false);
    readExecutionActions(build->findChild("PreActions"), scheme.preActions);
    readExecutionActions(build->findChild("PostActions"), scheme.postActions);

    if (const xml::Element *entries = build->findChild("BuildActionEntries")) {
      for (const xml::Element *element :
           entries->findChildren("BuildActionEntry")) {
        static const char *const Attributes[] = {
            "buildForTesting", "buildForRunning", "buildForProfiling",
            "buildForArchiving", "buildForAnalyzing"};
        BuildActionEntry entry;

        for (int i = 0; i < 5; ++i)
          entry.buildFor[i] = getBool(*element, Attributes[i], false);

        entry.buildable =
            readBuildable(element->findChild("BuildableReference"));
        scheme.buildActionEntries.push_back(entry);
      }
    }
  }

  scheme.testConfiguration = getConfiguration(root, "TestAction");
  scheme.launchConfiguration = getConfiguration(root, "LaunchAction");
  scheme.profileConfiguration = getConfiguration(root, "ProfileAction");
  scheme.analyzeConfiguration = getConfiguration(root, "AnalyzeAction");
  scheme.archiveConfiguration = getConfiguration(root, "ArchiveAction");

  if (const xml::Element *test = root.findChild("TestAction")) {
    scheme.testCoverage = getBool(*test, "codeCoverageEnabled", false);
    scheme.autocreatesTestPlan =
        getBool(*test, "shouldAutocreateTestPlan", false);

    if (const xml::Element *plans = test->findChild("TestPlans")) {
      for (const xml::Element *element :
           plans->findChildren("TestPlanReference")) {
        std::string reference;
        element->attribute("reference", reference);
        std::string name = util::getBaseName(
            reference.substr(reference.find(':') + 1));

        if (util::endsWith(name, ".xctestplan"))
          name.erase(name.size() - 11);

        scheme.testPlans.push_back(name);
        scheme.testPlanReferences.push_back(reference);
      }
    }

    if (const xml::Element *testables = test->findChild("Testables")) {
      for (const xml::Element *element :
           testables->findChildren("TestableReference"))
        scheme.testables.push_back(readTestable(*element));
    }

    for (const char *name : {"language", "region", "enableAddressSanitizer",
                             "enableThreadSanitizer", "enableUBSanitizer"}) {
      std::string value;

      if (test->attribute(name, value) && !value.empty() && value != "NO")
        scheme.unusedTestAttributes.push_back(name);
    }

    // Xcode shares them unless the attribute says otherwise.
    const xml::Element *shared = test;
    std::string share;

    if (!test->attribute("shouldUseLaunchSchemeArgsEnv", share) ||
        share == "YES")
      shared = root.findChild("LaunchAction");

    if (shared)
      readArguments(*shared, scheme);

    // Xcode 27.3 collects coverage in the test plan that it creates for a
    // test action with testables, whatever codeCoverageEnabled says.
    if (!scheme.testables.empty() &&
        getBool(*test, "shouldAutocreateTestPlan", false))
      scheme.testCoverage = true;
  }

  if (const xml::Element *launch = root.findChild("LaunchAction")) {
    if (const xml::Element *runnable =
            launch->findChild("BuildableProductRunnable"))
      scheme.runnable =
          readBuildable(runnable->findChild("BuildableReference"));
  }

  if (const xml::Element *profile = root.findChild("ProfileAction")) {
    if (const xml::Element *runnable =
            profile->findChild("BuildableProductRunnable"))
      scheme.profileRunnable =
          readBuildable(runnable->findChild("BuildableReference"));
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
