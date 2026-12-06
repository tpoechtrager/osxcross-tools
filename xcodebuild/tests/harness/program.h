/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_TESTS_HARNESS_PROGRAM_H
#define OSXCROSS_XCODEBUILD_TESTS_HARNESS_PROGRAM_H

// Runs the xcodebuild binary that tests/Makefile builds
// (tests/obj/xcodebuild).

#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

// Runs xcodebuild with the arguments in dir (default: the temporary
// directory of the test); 'env' adds "NAME=value" entries to a minimal
// environment of PATH=/usr/bin:/bin, HOME=<the temporary directory> and
// USER=tester, or replaces them.
ut::RunResult runXcodebuild(const std::vector<std::string> &args,
                            const std::string &dir = std::string(),
                            const std::vector<std::string> &env =
                                std::vector<std::string>());

// The path of the binary, as the invocation line shows it.
std::string xcodebuildPath();

// The directory of a test project in tests/projects/.
std::string projectDir(const std::string &name);

// Copies a test project into the temporary directory of the test and
// returns the path of the copy.
std::string copyProject(const std::string &name);

} // namespace harness

#endif // OSXCROSS_XCODEBUILD_TESTS_HARNESS_PROGRAM_H
