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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_TOOL_PATHS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_TOOL_PATHS_H

// Scripts that call plutil, PlistBuddy and ditto by their paths of macOS.

#include <string>

#include "plan/script-tools.h"

namespace plan {

struct ToolPaths {
  std::string script; // as it is to be run
  // For the log: what was replaced, or why nothing was; empty if the script
  // names no such path.
  std::string note;
};

// Replaces each fixed path of a tool that the host does not have by the path
// of the tool in tools.directory, if shell is a shell of the sh family. There
// is no parser for the script: a path in a comment or a here document is
// replaced too.
ToolPaths replaceToolPaths(const std::string &script, const std::string &shell,
                           const ScriptTools &tools);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_TOOL_PATHS_H
