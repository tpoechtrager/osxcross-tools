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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_SANDBOX_H
#define OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_SANDBOX_H

// Running Package.swift in a sandbox (common/base/platform/sandbox.h) on
// Linux, where SwiftPM runs it without one.
//
// SwiftPM compiles a manifest into a program and runs that. It takes the
// compiler for it from SWIFT_EXEC_MANIFEST. There it gets a script that calls
// this program with runConfined(), which runs the compiler in a sandbox and
// puts another such script in the place of the compiled manifest. So SwiftPM
// itself and git, which need the network and the caches in the home
// directory, run as before, and all code of a manifest is confined, also that
// of the packages that SwiftPM only reads while it chooses versions.

#include <string>
#include <vector>

namespace package {

// Defined when a manifest is compiled for the sandbox. The generated root
// package checks it, so that a SwiftPM that does not use
// SWIFT_EXEC_MANIFEST cannot go on without a sandbox.
extern const char *const SandboxCondition;

// Writes the script for SWIFT_EXEC_MANIFEST and the module cache of the
// compiler into dir. swift is the program next to the compiler. False with a
// message, also if this system has no sandbox.
bool prepareManifestSandbox(const std::string &dir, const std::string &swift,
                            std::string &script, std::string &error);

// True for the arguments with which the scripts call this program.
bool isConfinedCall(const std::vector<std::string> &args);

// Does what such arguments say. Returns the exit code.
int runConfined(const std::vector<std::string> &args);

} // namespace package

#endif // OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_SANDBOX_H
