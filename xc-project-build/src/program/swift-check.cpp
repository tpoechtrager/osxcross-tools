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

#include "plan/plan.h"
#include "plan/swift-compiler.h"
#include "plan/swift-flags.h"

namespace program {
namespace {

bool hasSwift(const exec::Target &target) {
  return std::any_of(
      target.steps.begin(), target.steps.end(),
      [](const plan::Step &step) { return step.usesSwift; });
}

// Why no Swift compiler can build the target; empty if each architecture
// has one.
std::string getCompilerError(const exec::Target &target) {
  const settings::Table &table = target.table;

  for (const std::string &arch : plan::getArchs(table)) {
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
  bool ok = true;

  for (const exec::Target &target : targets) {
    if (!hasSwift(target))
      continue;

    const std::vector<std::string> errors =
        plan::getSwiftSettingErrors(target.table);

    for (const std::string &error : errors) {
      std::cout << "error: " << error << " (in target '" << target.name
                << "' from project '" << target.projectName << "')\n";
      ok = false;
    }

    // Without valid settings, such as for Mac Catalyst, there is no
    // compiler to ask.
    if (!errors.empty())
      continue;

    const std::string error = getCompilerError(target);

    if (!error.empty()) {
      std::cout << "error: " << error << "\n";
      ok = false;
    }
  }

  std::cout << std::flush;
  return ok;
}

} // namespace program
