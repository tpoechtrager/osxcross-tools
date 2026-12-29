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


#include "program/list.h"

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/json/json.h"

namespace program {
namespace {

std::vector<std::string> getTargetNames(const project::Project &project) {
  std::vector<std::string> names;

  for (const project::Target *target : project.getTargets())
    names.push_back(target->name);

  return names;
}

std::vector<std::string> getSchemeNames(const project::Container &c) {
  std::vector<std::string> names;

  for (const project::Scheme &scheme : c.schemes) {
    if (!scheme.hidden)
      names.push_back(scheme.listName);
  }

  return names;
}

std::string getDefaultConfiguration(const project::Project &project) {
  auto it = project.configurationLists.find(project.buildConfigurationList);
  return it == project.configurationLists.end()
             ? std::string()
             : it->second.defaultConfigurationName;
}

void appendSection(std::string &out, const char *title,
                   const std::vector<std::string> &names) {
  out += std::string("    ") + title + ":\n";

  for (const std::string &name : names)
    out += "        " + name + "\n";

  out += "\n";
}

// Empty for a scheme that does not use test plans.
std::vector<std::string> getTestPlanNames(const project::Scheme &scheme) {
  if (scheme.testPlans.empty() && scheme.autocreatesTestPlan)
    return {scheme.name};

  return scheme.testPlans;
}

plist::Value toArray(const std::vector<std::string> &names) {
  plist::Value array = plist::makeArray();

  for (const std::string &name : names)
    array.append(plist::makeString(name));

  return array;
}

} // unnamed namespace

std::string formatList(const project::Container &container) {
  std::string out;

  if (container.isWorkspace) {
    out += "Information about workspace \"" + container.workspace.name +
           "\":\n";
    appendSection(out, "Schemes", getSchemeNames(container));
    return out;
  }

  const project::Project &project = container.projects[0];
  out += "Information about project \"" + project.name + "\":\n";
  appendSection(out, "Targets", getTargetNames(project));
  appendSection(out, "Build Configurations",
                project.getConfigurationNames());

  const std::string defaultConfiguration = getDefaultConfiguration(project);

  if (!defaultConfiguration.empty())
    out += "    If no build configuration is specified and -scheme is not "
           "passed then \"" +
           defaultConfiguration + "\" is used.\n\n";

  appendSection(out, "Schemes", getSchemeNames(container));
  return out;
}

std::string formatListJSON(const project::Container &container) {
  plist::Value info = plist::makeDict();
  plist::Value root = plist::makeDict();

  if (container.isWorkspace) {
    info.set("name", plist::makeString(container.workspace.name));
    info.set("schemes", toArray(getSchemeNames(container)));
    root.set("workspace", info);
    return json::write(root);
  }

  const project::Project &project = container.projects[0];
  info.set("configurations", toArray(project.getConfigurationNames()));
  info.set("name", plist::makeString(project.name));
  info.set("schemes", toArray(getSchemeNames(container)));
  info.set("targets", toArray(getTargetNames(project)));
  root.set("project", info);
  return json::write(root);
}

std::string formatTestPlans(const project::Scheme &scheme) {
  const std::vector<std::string> names = getTestPlanNames(scheme);

  if (names.empty())
    return "The scheme \"" + scheme.name +
           "\" is not configured to use test plans.\n";

  std::string out =
      "Test plans associated with the scheme \"" + scheme.name + "\":\n";

  for (const std::string &name : names)
    out += "        " + name + "\n";

  return out;
}

std::string formatTestPlansJSON(const project::Scheme &scheme) {
  plist::Value plans = plist::makeArray();

  for (const std::string &name : getTestPlanNames(scheme)) {
    plist::Value plan = plist::makeDict();
    plan.set("name", plist::makeString(name));
    plans.append(plan);
  }

  // A property list has no null.
  if (getTestPlanNames(scheme).empty())
    return "{\n  \"testPlans\" : null\n}\n";

  plist::Value root = plist::makeDict();
  root.set("testPlans", plans);
  return json::write(root);
}

} // namespace program
