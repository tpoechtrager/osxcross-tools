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


#include "program/swift-check.h"

#include <algorithm>
#include <iostream>
#include <map>
#include <set>

#include "plan/plan.h"
#include "plan/swift-compiler.h"
#include "plan/swift-flags.h"

namespace program {
namespace {

// The architectures with Swift sources; the others need no compiler, and
// their settings do not matter.
std::vector<std::string> getSwiftArchs(const exec::Target &target) {
  std::vector<std::string> archs;

  for (const plan::Step &step : target.steps) {
    if (!step.swiftArch.empty())
      archs.push_back(step.swiftArch);
  }

  return archs;
}

// A .swiftmodule directory that an XCFramework and another XCFramework or
// target write into: their files would replace each other, or make a module
// of two libraries.
bool checkModuleProducers(const std::vector<exec::Target> &targets) {
  struct Producer {
    std::string xcframework; // empty for a target
    std::string target;
  };
  std::map<std::string, Producer> producers;
  std::set<std::string> reported;

  for (const exec::Target &target : targets) {
    for (const plan::Step &step : target.steps) {
      Producer producer;
      producer.target = target.name;

      if (step.kind == "ProcessXCFramework" && step.command.size() > 2)
        producer.xcframework = step.command[2];

      for (const std::string &output : step.outputs) {
        const size_t end = output.find(".swiftmodule/");

        if (end == std::string::npos)
          continue;

        const std::string dir = output.substr(0, end + 12);
        const auto first = producers.insert(std::make_pair(dir, producer));
        const Producer &other = first.first->second;

        if (other.xcframework == producer.xcframework ||
            !reported.insert(dir).second)
          continue;

        const auto name = [](const Producer &p) {
          return p.xcframework.empty() ? "target '" + p.target + "'"
                                       : "'" + p.xcframework + "'";
        };
        std::cout << "error: Multiple commands produce '" << dir
                  << "': " << name(other) << " and " << name(producer)
                  << "\n";
      }
    }
  }

  return reported.empty();
}

// Why the settings stop the build, without repeated messages.
std::vector<std::string>
getSettingErrors(const exec::Target &target,
                 const std::vector<std::string> &archs) {
  std::vector<std::string> errors;

  for (const std::string &arch : archs) {
    for (const std::string &error : plan::getSwiftSettingErrors(
             plan::getArchSettings(target.table, arch))) {
      if (std::find(errors.begin(), errors.end(), error) == errors.end())
        errors.push_back(error);
    }
  }

  return errors;
}

// Why no Swift compiler can build the target; empty if each of the
// architectures has one.
std::string getCompilerError(const exec::Target &target,
                             const std::vector<std::string> &archs) {
  const settings::Table &table = target.table;

  for (const std::string &arch : archs) {
    const settings::Table archTable = plan::getArchSettings(table, arch);
    const plan::SwiftCompiler compiler =
        plan::getSwiftCompiler(archTable, arch);

    if (compiler.error.empty())
      continue;

    const std::string setting = archTable.get("SWIFT_EXEC");
    return "target '" + target.name + "' has Swift sources, but " +
           (setting.empty() || setting == "swiftc"
                ? "xcrun finds no Swift compiler for SDK " +
                      table.get("SDK_NAME")
                : "SWIFT_EXEC '" + setting + "' cannot be used") +
           ": " + compiler.error;
  }

  return std::string();
}

} // unnamed namespace

bool checkSwift(const std::vector<exec::Target> &targets) {
  bool ok = checkModuleProducers(targets);

  for (const exec::Target &target : targets) {
    const std::vector<std::string> archs = getSwiftArchs(target);
    const std::vector<std::string> errors = getSettingErrors(target, archs);

    for (const std::string &error : errors) {
      std::cout << "error: " << error << " (in target '" << target.name
                << "' from project '" << target.projectName << "')\n";
      ok = false;
    }

    // Without valid settings, such as for Mac Catalyst, there is no
    // compiler to ask.
    if (!errors.empty())
      continue;

    const std::string error = getCompilerError(target, archs);

    if (!error.empty()) {
      std::cout << "error: " << error << "\n";
      ok = false;
    }
  }

  std::cout << std::flush;
  return ok;
}

} // namespace program
