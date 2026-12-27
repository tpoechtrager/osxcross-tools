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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_COMPILER_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_COMPILER_H

// The Swift compiler of a target: the swiftc that xcrun finds for the SDK,
// or the program that SWIFT_EXEC names, and what it says about a triple.

#include <string>
#include <vector>

#include "settings/table.h"

namespace plan {

struct SwiftCompiler {
  // The arguments of swiftc at the start, such as
  // xcrun --sdk <SDKROOT> swiftc.
  std::vector<std::string> command;
  // The compiler, an input of the compile step; empty if it is not known.
  std::string file;
  // The output of --version. A step that runs the compiler has it as its
  // toolIdentity, so that a new compiler makes it run again.
  std::string version;
  // The name of the module files, such as "arm64-apple-macos".
  std::string moduleTriple;
  // The directories of the Swift runtime, for -L of the link.
  std::vector<std::string> runtimeLibraryPaths;
  // Where the compiler keeps the files of its platforms; empty if it does not
  // say.
  std::string resourcePath;
  // Why the compiler cannot build, such as the first line of the message of
  // xcrun; empty if it can. moduleTriple is then made from the settings.
  std::string error;
};

// The compiler for the architecture arch of the settings, with the triple
// that -target gets: the SDK decides what swiftc builds for. It asks each
// compiler once for each SDK and triple and remembers the answer.
SwiftCompiler getSwiftCompiler(const settings::Table &archTable,
                                      const std::string &arch);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_COMPILER_H
