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


#include "program/test-plan.h"

#include "common/base/json/json.h"
#include "common/base/util/file.h"
#include "project/workspace.h"

namespace program {
namespace {

std::vector<std::string> readStrings(const json::Value &list) {
  std::vector<std::string> strings;

  for (const json::Value &value : list.values)
    strings.push_back(value.string);

  return strings;
}

bool isDisabled(const json::Value &entry) {
  const json::Value &enabled = entry["enabled"];
  return enabled.type == json::Value::BOOLEAN && !enabled.boolean;
}

class PlanReader {
public:
  PlanReader(const std::string &plan, std::vector<std::string> &warnings)
      : plan(plan), warnings(warnings) {}

  // The options of "defaultOptions" or of a configuration. A list of the
  // configuration replaces that of the defaults.
  void readOptions(const json::Value &options, TestConfiguration &config) {
    for (size_t i = 0; i < options.keys.size(); ++i) {
      const std::string &key = options.keys[i];
      const json::Value &value = options.values[i];

      if (key == "commandLineArgumentEntries") {
        config.arguments.clear();

        for (const json::Value &entry : value.values) {
          if (!isDisabled(entry))
            config.arguments.push_back(entry["argument"].string);
        }
      } else if (key == "environmentVariableEntries") {
        config.environment.clear();

        for (const json::Value &entry : value.values) {
          if (!isDisabled(entry))
            config.environment.push_back(
                {entry["key"].string, entry["value"].string});
        }
      } else if (key == "testTimeoutsEnabled") {
        config.timeoutsEnabled = value.boolean;
      } else if (key != "targetForVariableExpansion") {
        warn(key);
      }
    }
  }

  bool readTarget(const json::Value &entry, project::Testable &testable) {
    for (size_t i = 0; i < entry.keys.size(); ++i) {
      const std::string &key = entry.keys[i];
      const json::Value &value = entry.values[i];

      // Newer plans can list suites of Swift Testing in an object.
      if ((key == "skippedTests" || key == "selectedTests") &&
          value.isArray()) {
        (key == "skippedTests" ? testable.skippedTests
                               : testable.selectedTests) = readStrings(value);
      } else if (key != "target" && key != "enabled") {
        warn(key);
      }
    }

    const json::Value &target = entry["target"];
    testable.blueprintIdentifier = target["identifier"].string;
    testable.blueprintName = target["name"].string;
    testable.referencedContainer = target["containerPath"].string;
    return !isDisabled(entry);
  }

private:
  void warn(const std::string &key) {
    const std::string warning = "warning: test plan '" + plan +
                                "': the option '" + key +
                                "' is not written to the .xctestrun file";

    for (const std::string &other : warnings) {
      if (other == warning)
        return;
    }

    warnings.push_back(warning);
  }

  std::string plan;
  std::vector<std::string> &warnings;
};

bool readPlanFile(const std::string &path, TestPlan &plan,
                  std::vector<std::string> &warnings, std::string &error) {
  util::Bytes data;
  json::Value root;

  if (!util::readFile(path, data) ||
      !json::parse(util::toString(data), root) || !root.isObject()) {
    error = "cannot read the test plan " + path;
    return false;
  }

  PlanReader reader(plan.name, warnings);
  TestConfiguration defaults;
  reader.readOptions(root["defaultOptions"], defaults);

  for (const json::Value &entry : root["configurations"].values) {
    TestConfiguration config = defaults;
    config.name = entry["name"].string;
    reader.readOptions(entry["options"], config);
    plan.configurations.push_back(config);
  }

  for (const json::Value &entry : root["testTargets"].values) {
    project::Testable testable;

    if (reader.readTarget(entry, testable))
      plan.targets.push_back(testable);
  }

  return true;
}

} // unnamed namespace

bool readTestPlans(const project::Scheme &scheme,
                   std::vector<TestPlan> &plans,
                   std::vector<std::string> &warnings, std::string &error) {
  const std::string containerDir = util::getDirName(scheme.containerPath);

  for (const std::string &name : scheme.unusedTestAttributes)
    warnings.push_back("warning: scheme '" + scheme.name + "': '" + name +
                       "' of the test action is not followed");

  for (size_t i = 0; i < scheme.testPlans.size(); ++i) {
    TestPlan plan;
    plan.name = scheme.testPlans[i];
    plan.fromFile = true;

    if (!readPlanFile(project::resolveLocation(scheme.testPlanReferences[i],
                                               containerDir, containerDir),
                      plan, warnings, error))
      return false;

    plans.push_back(plan);
  }

  if (!plans.empty())
    return true;

  TestPlan plan;
  TestConfiguration config;
  config.name = "Test Scheme Action";
  config.arguments = scheme.testArguments;
  config.environment = scheme.testEnvironment;
  plan.configurations.push_back(config);

  if (scheme.autocreatesTestPlan)
    plan.name = scheme.name;

  for (const project::Testable &testable : scheme.testables) {
    if (!testable.skipped)
      plan.targets.push_back(testable);
  }

  plans.push_back(plan);
  return true;
}

} // namespace program
