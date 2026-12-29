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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_SCRIPT_TOOLS_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_SCRIPT_TOOLS_H

// Scripts of projects are written for the programs of macOS. Where those of
// the host do not take their options, scripts find a sed and an ln in front of
// PATH that translate the options and then start the next program of the name
// in PATH:
//
//   sed -i '' ...   -> sed -i ...    (Linux with GNU or busybox sed, OpenBSD)
//   ln -h ...       -> ln -n ...     (Linux)
//
// Scripts also find the plutil, PlistBuddy and ditto of these tools there, as
// links. macOS has its own.

#include <string>
#include <vector>

#include "plan/script-tools.h"

namespace exec {

// Looks for the tools next to the program at programPath, then in PATH. Ours
// come first since other programs have these names, such as the plutil of the
// Swift toolchain for Linux. None on macOS.
plan::ScriptTools findScriptTools(const std::string &programPath);

// Writes the programs and the links to the tools into dir, and the marker file
// by which they recognize such a directory and skip it in their search. Files
// that already have the right content are left alone. False if a file cannot
// be written.
bool writeScriptTools(
    const std::string &dir, bool sed, bool ln,
    const std::vector<plan::ScriptTool> &tools =
        std::vector<plan::ScriptTool>());

// Adds a PATH with the programs to the environment of a script. The directory
// is below XDG_CACHE_HOME or ~/.cache, one for each set of programs, and
// stays, since a script may record the path of a program, as configure does.
// A PATH that the environment already has keeps its entries behind them. Adds
// nothing if there is no program or the directory cannot be written.
void addScriptTools(std::vector<std::string> &environment,
                    const plan::ScriptTools &tools = plan::ScriptTools());

// The programs that addScriptTools() gives a script, for the signature of a
// step that runs one: it runs again if they change. Empty if it adds none.
std::string getScriptToolsSignature(
    const plan::ScriptTools &tools = plan::ScriptTools());

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_SCRIPT_TOOLS_H
