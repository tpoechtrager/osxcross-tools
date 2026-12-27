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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_FLAGS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_FLAGS_H

// The arguments of swiftc that the build settings name.
//
// The order and the defaults are those of the Swift specification of Xcode
// 27.3 and of the commands in its build logs; -showBuildSettings does not
// print most of the defaults.

#include <string>
#include <vector>

#include "settings/table.h"

namespace plan {

// What stops the build of a target with Swift sources: a SWIFT_VERSION
// that Xcode refuses, or a setting of a feature that xc-project-build does
// not have. Messages without "error: "; empty if nothing does.
std::vector<std::string> getSwiftSettingErrors(const settings::Table &table);

// The names of settings that would change the command of swiftc in Xcode and
// that are left out here.
std::vector<std::string>
getIgnoredSwiftSettings(const settings::Table &table);

// SWIFT_ENABLE_LIBRARY_EVOLUTION and SWIFT_EMIT_MODULE_INTERFACE, which
// BUILD_LIBRARY_FOR_DISTRIBUTION sets for a project that does not set them.
bool isSwiftLibraryEvolution(const settings::Table &table);
bool emitsSwiftInterface(const settings::Table &table);

// SWIFT_MODULE_NAME, the name of the module.
std::string getSwiftModuleName(const settings::Table &table);

// SWIFT_OBJC_INTERFACE_HEADER_NAME, "<module>-Swift.h" by default.
std::string getSwiftHeaderName(const settings::Table &table);

// Whether that header goes into the public headers of a framework.
bool installsSwiftHeader(const settings::Table &table);

// Whether swiftc compiles the whole module in one job
// (-whole-module-optimization) instead of one job for each batch of files.
bool isSwiftWholeModule(const settings::Table &table);

// The parts of the arguments of swiftc between which the compile step has
// others.
struct SwiftOptions {
  // -module-name and the optimization; before the @file list.
  std::vector<std::string> module;
  // Compilation conditions, OTHER_SWIFT_FLAGS and language features; before
  // -sdk and -target.
  std::vector<std::string> language;
  // From -g to -swift-version; after -target.
  std::vector<std::string> codegen;
};

// sources are the Swift sources of the target: a single one that is not
// main.swift is compiled with -parse-as-library.
SwiftOptions getSwiftOptions(const settings::Table &table,
                             const std::vector<std::string> &sources);

// -I, -Isystem and -F of the products, SWIFT_INCLUDE_PATHS,
// SWIFT_SYSTEM_INCLUDE_PATHS, FRAMEWORK_SEARCH_PATHS and
// SYSTEM_FRAMEWORK_SEARCH_PATHS. Relative directories stay relative to
// SRCROOT, the -working-directory of the step.
std::vector<std::string> getSwiftSearchPaths(const settings::Table &table);

// The arguments for the Clang importer: headerArguments, the header maps
// and header search paths of the C compiler, and then
// GCC_PREPROCESSOR_DEFINITIONS, each after -Xcc.
std::vector<std::string>
getSwiftClangOptions(const settings::Table &table,
                     const std::vector<std::string> &headerArguments);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_FLAGS_H
