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
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/plan.h"
#include "plan/swift-compiler.h"
#include "plan/swift-flags.h"
#include "sdk/sdk.h"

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
// of two libraries. Of two targets, only a file that both write is an error:
// Xcode lets them build one module for different architectures.
bool checkModuleProducers(const std::vector<exec::Target> &targets) {
  struct Producer {
    std::string xcframework; // empty for a target
    std::string target;
  };
  std::map<std::string, Producer> producers;
  std::map<std::string, const exec::Target *> writers; // targets, by file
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

        const auto name = [](const Producer &p) {
          return p.xcframework.empty() ? "target '" + p.target + "'"
                                       : "'" + p.xcframework + "'";
        };
        const auto report = [&](const std::string &path,
                                const std::string &first) {
          if (reported.insert(dir).second)
            std::cout << "error: Multiple commands produce '" << path
                      << "': " << first << " and " << name(producer) << "\n";
        };

        if (other.xcframework != producer.xcframework) {
          report(dir, name(other));
        } else if (producer.xcframework.empty()) {
          const exec::Target *writer =
              writers.insert(std::make_pair(output, &target)).first->second;

          if (writer != &target)
            report(output, "target '" + writer->name + "'");
        }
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

// The oldest version of the system of a platform that has Swift itself; empty
// if the architecture has no older ones. For a deployment target below it,
// the compiler needs a file with the layouts of the types of that system.
std::string getFirstSwiftSystem(const std::string &platform,
                                const std::string &arch) {
  const bool arm64 = util::startsWith(arch, "arm64") && arch != "arm64_32";

  // These systems had Swift before their first version on arm64.
  if (arm64 &&
      (platform == "macosx" || util::endsWith(platform, "simulator")))
    return std::string();

  if (platform == "macosx")
    return "10.14.4";

  if (util::startsWith(platform, "iphone") ||
      util::startsWith(platform, "appletv"))
    return "12.2";

  return util::startsWith(platform, "watch") ? "5.2" : std::string();
}

long getVersionNumber(const std::string &version) {
  return std::strtol(sdk::formatVersionNumber(version, 3).c_str(), nullptr,
                     10);
}

// Why the compiler cannot build for the deployment target of one of the
// architectures, which it would only say with the name of a file that it
// lacks; empty if it can.
std::string getDeploymentError(const exec::Target &target,
                               const std::vector<std::string> &archs) {
  for (const std::string &arch : archs) {
    const settings::Table archTable =
        plan::getArchSettings(target.table, arch);
    const std::string platform = archTable.get("PLATFORM_NAME");
    const std::string name =
        archTable.get("DEPLOYMENT_TARGET_SETTING_NAME");
    const std::string value = archTable.get(name);
    const std::string first = getFirstSwiftSystem(platform, arch);
    const std::string resources =
        plan::getSwiftCompiler(archTable, arch).resourcePath;

    if (value.empty() || first.empty() || resources.empty() ||
        getVersionNumber(value) >= getVersionNumber(first) ||
        util::isRegularFile(resources + "/" + platform + "/layouts-" + arch +
                            ".yaml"))
      continue;

    return name + " is " + value + ", but the Swift compiler builds for " +
           arch + " only from " + first + " (in target '" + target.name +
           "' from project '" + target.projectName + "')";
  }

  return std::string();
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

    std::string error = getCompilerError(target, archs);

    if (error.empty())
      error = getDeploymentError(target, archs);

    if (!error.empty()) {
      std::cout << "error: " << error << "\n";
      ok = false;
    }
  }

  std::cout << std::flush;
  return ok;
}

} // namespace program
