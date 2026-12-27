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


#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_PROGRAM_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_PROGRAM_H

// Runs the xc-project-build binary that tests/Makefile builds
// (tests/obj/xc-project-build).

#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

// Runs xc-project-build with the arguments in dir (default: the temporary
// directory of the test); 'env' adds "NAME=value" entries to a minimal
// environment of PATH=/usr/bin:/bin, HOME=<the temporary directory>,
// USER=tester, OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=NO and
// ACTOOL= (no asset compiler), or
// replaces them. 'program' is the path to run instead of
// programPath().
ut::RunResult runProgram(const std::vector<std::string> &args,
                         const std::string &dir = std::string(),
                         const std::vector<std::string> &env =
                          std::vector<std::string>(),
                         const std::string &program = std::string());

// The path of the binary, as the invocation line shows it.
std::string programPath();

// The path of the link xcodebuild to the binary.
std::string linkPath();

// The directory of a test project in tests/projects/.
std::string projectDir(const std::string &name);

// Copies a test project into the temporary directory of the test and
// returns the path of the copy.
std::string copyProject(const std::string &name);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_PROGRAM_H
