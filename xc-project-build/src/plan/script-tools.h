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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_SCRIPT_TOOLS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_SCRIPT_TOOLS_H

// The tools that scripts of projects get (exec/script-tools.h).

#include <string>
#include <vector>

namespace plan {

// A program of macOS that the host has under another path.
struct ScriptTool {
  std::string name;
  std::string fixedPath; // where macOS has it
  std::string path;      // the program that was found
  std::string identity;  // changes when the file is replaced
};

struct ScriptTools {
  std::vector<ScriptTool> tools;
  // Where the script finds them by their names; empty if there are none.
  std::string directory;
};

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_SCRIPT_TOOLS_H
