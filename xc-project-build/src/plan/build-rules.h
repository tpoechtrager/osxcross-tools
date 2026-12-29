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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_BUILD_RULES_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_BUILD_RULES_H

// Build rules of a target with a script. The variables and names of the
// steps are those of a build log of Xcode 27.3.

#include <string>
#include <vector>

#include "plan/plan.h"
#include "project/project.h"
#include "settings/table.h"

namespace plan {

// True if the rule runs a script.
bool isScriptRule(const project::BuildRule &rule);

struct RuleOutput {
  std::string path;
  std::string compilerFlags; // for the compiler of the file
};

struct RuleRun {
  std::string arch; // empty for a run for all architectures
  // Without the kind of title, which is the caller's.
  Step step;
  std::vector<RuleOutput> outputs;
  std::string note; // of replaceToolPaths()
};

// The runs of the script for the file 'input': one for each of 'archs' if
// the rule runs once per architecture, otherwise one. 'archs' is empty for
// a file that is not compiled. 'flags' are those of the file. 'tools' are
// those that the script gets.
std::vector<RuleRun> planRuleScript(const project::BuildRule &rule,
                                    const std::string &input,
                                    const std::string &flags,
                                    const std::vector<std::string> &archs,
                                    const settings::Table &table,
                                    const ScriptTools &tools = ScriptTools());

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_BUILD_RULES_H
