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


#include "plan/legacy.h"

#include <vector>

#include "common/base/util/file.h"

namespace plan {

Step planLegacyTarget(const project::Target &target,
                      const settings::Table &table,
                      const std::string &action) {
  const std::string value = action == "build" ? std::string() : action;
  settings::Table settings = table;
  settings.push("ACTION", value);

  const auto resolve = [&settings](const std::string &path) {
    return path.empty() || path[0] == '/'
               ? path
               : util::joinPath(settings.get("SRCROOT"), path);
  };

  Step step;
  step.kind = "ExternalBuildToolExecution";
  step.title = quotePlanArgument(target.name);
  step.dir = resolve(settings.expand(target.buildWorkingDirectory));

  if (step.dir.empty())
    step.dir = settings.get("SRCROOT");

  const std::string tool = settings.expand(target.buildToolPath);

  if (tool.empty()) {
    step.error = "the legacy target has no build tool";
    return step;
  }

  step.command = {tool};

  for (const std::string &argument :
       settings.expandList(target.buildArgumentsString))
    step.command.push_back(argument);

  step.environment = {"ACTION=" + value};
  step.settingsInEnvironment = target.passBuildSettingsInEnvironment;
  step.barrier = true;
  step.always = true;
  return step;
}

} // namespace plan
