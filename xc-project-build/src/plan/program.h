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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_PROGRAM_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_PROGRAM_H

// The programs that steps run: those that xcrun finds, or those that a
// build setting such as CC or SWIFT_EXEC names.

#include <functional>
#include <string>
#include <vector>

namespace plan {

// The program of a compile or link step.
struct Program {
  std::vector<std::string> command; // its arguments at the start
  std::string file; // the program that a change of rebuilds; may be empty
};

// The program that value, of a setting, names in place of tool, the one
// that xcrun finds: a path, relative to root, or one name, which xcrun
// looks up first. A value of several words is one name. An empty value and
// the name of the tool give {"xcrun", tool}. False if the value is not a
// program that can run; program then has the value as its command.
bool findProgram(const std::string &value, const std::string &root,
                 const std::string &tool, Program &program);

// The entries of PATH, also the empty ones.
std::vector<std::string> getPathEntries();

// The first executable file of that name in PATH, of those that accept takes
// with their PATH entry; empty if there is none.
std::string findInPath(
    const std::string &name,
    const std::function<bool(const std::string &dir, const std::string &file)>
        &accept = nullptr);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_PROGRAM_H
