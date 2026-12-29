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


#include "program/scheme-actions.h"

#include <cstdlib>

#include <unistd.h>

#include "build/settings.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "exec/script-tools.h"
#include "plan/plan.h"
#include "plan/tool-paths.h"

namespace program {
namespace {

// The NAME=value entries with the settings of the target that
// EnvironmentBuildable names; none if it names no target of the container.
std::vector<std::string>
getTargetEnvironment(const project::Container &container,
                     const Selection &selection,
                     const project::BuildableReference &buildable,
                     const std::string &action) {
  std::vector<std::string> environment;
  // "container:path/Name.xcodeproj"
  const std::string &reference = buildable.referencedContainer;
  const std::string name =
      util::getBaseName(reference.substr(reference.find(':') + 1));

  for (const project::Project &project : container.projects) {
    if (name != util::getBaseName(project.path))
      continue;

    const project::Target *target =
        project.findTarget(buildable.blueprintName);
    build::TargetSettings settings;
    std::string error;

    if (!target || !build::makeSettings(project, *target, selection.request,
                                        settings, error))
      continue;

    build::resolveBuildPaths(settings.table);
    settings.table.push("ACTION", action);

    for (const std::string &setting : settings.table.getNames()) {
      // The scripts keep the PATH of this process.
      if (setting != "PATH")
        environment.push_back(setting + "=" + settings.table.get(setting));
    }

    break;
  }

  return environment;
}

// Runs one script and prints what it printed. False if it fails.
bool runScript(const project::ExecutionAction &action,
               std::vector<std::string> environment,
               const std::string &title, const SchemeActionOptions &options,
               std::ostream &out) {
  const char *tmp = getenv("TMPDIR");
  std::string dir = util::joinPath(tmp && *tmp ? tmp : "/tmp",
                                   "SchemeScriptAction-XXXXXX");

  if (!options.dryRun && !mkdtemp(&dir[0])) {
    out << "error: unable to create a temporary directory\n";
    return false;
  }

  const std::string script = util::joinPath(dir, "script.sh");
  const std::string shell =
      action.shellToInvoke.empty() ? "/bin/sh" : action.shellToInvoke;
  const plan::ToolPaths text =
      plan::replaceToolPaths(action.scriptText, shell, options.scriptTools);

  if (!options.quiet)
    out << "SchemeAction " << plan::quotePlanArgument(title) << " "
        << plan::quotePlanArgument(script) << "\n    /bin/sh -c "
        << plan::quotePlanArgument(script) << "\n";

  if (options.dryRun) {
    out << "\n";
    return true;
  }

  bool ok = false;
  std::string error;
  platform::Process process;

  if (!text.note.empty() && !options.quiet)
    out << text.note << " (scheme action '" << title << "')\n";

  if (util::writeFile(script, util::toBytes("#!" + shell + "\n" +
                                            text.script + "\n")) &&
      util::setMode(script, 0755) &&
      platform::startProcess({"/bin/sh", "-c",
                              plan::quotePlanArgument(script)},
                             dir, environment, process, error)) {
    std::vector<platform::Process *> running = {&process};
    platform::waitForAny(running);
    out << process.output;

    if (!process.output.empty() &&
        process.output[process.output.size() - 1] != '\n')
      out << "\n";

    ok = process.exitCode == 0;
  } else {
    out << "error: " << (error.empty() ? "unable to write " + script : error)
        << "\n";
  }

  if (!options.quiet)
    out << "\n";

  out << std::flush;
  util::removeTree(dir);
  return ok;
}

} // unnamed namespace

bool runSchemeActions(const project::Container &container,
                      const Selection &selection, bool post,
                      const SchemeActionOptions &options, std::ostream &out,
                      std::vector<std::string> &failures) {
  if (!selection.scheme)
    return true;

  const std::vector<project::ExecutionAction> &actions =
      post ? selection.scheme->postActions : selection.scheme->preActions;
  const std::string workspace = platform::getAbsolutePath(
      container.isWorkspace
          ? container.path
          : util::joinPath(container.path, "project.xcworkspace"));
  bool ok = true;
  bool first = true;

  for (const project::ExecutionAction &action : actions) {
    if (action.scriptText.empty())
      continue;

    if (first && !options.quiet)
      out << (post ? "Run post-actions" : "Run pre-actions") << "\n\n";

    first = false;
    std::vector<std::string> environment = getTargetEnvironment(
        container, selection, action.environmentBuildable, options.action);

    // Without a target, ACTION is empty.
    if (environment.empty())
      environment.push_back("ACTION=");

    environment.push_back("SCHEME_NAME=" + selection.scheme->name);
    environment.push_back("SCHEME_ACTION_NAME=" + action.title);
    environment.push_back("WORKSPACE_PATH=" + workspace);

    if (!options.dryRun)
      exec::addScriptTools(environment, options.scriptTools);

    if (!runScript(action, environment, action.title, options, out)) {
      failures.push_back("Run custom shell script '" + action.title + "'");
      ok = false;
    }
  }

  return ok;
}

} // namespace program
