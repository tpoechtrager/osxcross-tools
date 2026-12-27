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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_H

// The steps for the Swift sources of a target. The planner in plan.cpp calls
// these functions in the Compile Sources phase:
//
//   planSwiftCompile()   for each architecture: the list of the sources, the
//                        output file map and one run of swiftc, which writes
//                        the objects, the module and the Objective-C header
//   planSwiftHeader()    merges the headers of the architectures
//   getSwiftModuleFiles() what is copied to the place where the targets that
//                        import the module find it
//
// Xcode runs the Swift driver itself and shows its jobs one by one, so that a
// target can start as soon as the module that it imports is there. Here,
// swiftc is one step, and a target starts after the ones that it depends on.

#include <string>
#include <vector>

#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

// The kinds of the steps, as Apple's log writes them.
extern const char *const SwiftCompileKind; // "SwiftDriver\ Compilation"
extern const char *const SwiftHeaderKind;  // "SwiftMergeGeneratedHeaders"
// "SwiftDriver\ Interface\ Verification"
extern const char *const SwiftVerificationKind;

struct SwiftSource {
  std::string path;
  std::string object;
};

// The module of the Objective-C headers of a framework, which its Swift
// sources import; see plan/swift-module-map.h.
struct SwiftUnderlyingModule {
  bool importsObjC = false;
  // The overlay without the Swift header, and the module map in it; empty if
  // the framework has no Swift header.
  std::string overlay;
  std::string unextended;
  std::string mapped; // the map in the framework that it replaces
};

// What the compile step of an architecture gets from the planner.
struct SwiftInputs {
  std::string arch;
  std::string triple;
  std::vector<SwiftSource> sources;
  // The header maps and header search paths of the C compiler.
  std::vector<std::string> headerArguments;
  // Where the modules of targets are that build into another directory than
  // BUILT_PRODUCTS_DIR.
  std::vector<std::string> moduleDirs;
  // The absolute path of SWIFT_OBJC_BRIDGING_HEADER; empty without one.
  std::string bridgingHeader;
  SwiftUnderlyingModule underlyingModule;
  // How many files the compiler works on at the same time.
  int jobs = 1;
};

// A copy of a file of the module.
struct SwiftModuleFile {
  std::string source;
  std::string destination;
};

// The names, without suffix, that files of the module as a whole have in the
// directory of the objects.
std::vector<std::string> getSwiftModuleStems(const std::string &targetName);

// archTable has the settings of the architecture. The inputs of the last
// step are only the files that are known here; the planner adds the headers
// that it finds through headerArguments.
//
// The check of the module interfaces is part of the compile step, unless the
// module of the framework needs the Swift header. Then verification gets the
// check as a step of its own, whose command is empty otherwise. Its inputs
// lack the headers, which the planner adds.
std::vector<Step> planSwiftCompile(const settings::Table &archTable,
                                   const SwiftInputs &inputs,
                                   Step &verification);

// Where the merged header goes: into the public headers of a framework,
// otherwise into SWIFT_OBJC_INTERFACE_HEADER_DIR or DERIVED_FILE_DIR. Empty
// if the settings turn it off.
std::string getSwiftHeaderPath(const settings::Table &table);

// The step that writes the header at path for all architectures.
Step planSwiftHeader(const settings::Table &table,
                     const std::vector<std::string> &archs,
                     const std::string &path);

// <module>.swiftmodule, a directory: in the Modules folder of a framework, or
// in BUILT_PRODUCTS_DIR, also for a product that is installed. Empty with
// SWIFT_INSTALL_MODULE = NO.
std::string getSwiftModuleDir(const settings::Table &table);

// The files that belong into dir for the architectures.
std::vector<SwiftModuleFile>
getSwiftModuleFiles(const settings::Table &table,
                    const std::vector<std::string> &archs,
                    const std::string &dir);

// The directories with the libraries of the Swift runtime for the link. The
// objects name the libraries, and only Apple's linker knows where they are.
std::vector<std::string>
getSwiftLibraryDirs(const settings::Table &archTable, const std::string &arch);

// The settings for the options of a link of Swift objects: Xcode gives it the
// runpath of the Swift runtime of the system before those of
// LD_RUNPATH_SEARCH_PATHS.
settings::Table getSwiftLinkSettings(const settings::Table &archTable);

// The arguments that follow the options of the linker driver: -L of the Swift
// runtime, for a link that takes Swift objects of this build or of a library.
// With objects of the target's own Swift sources also what Xcode adds for
// them: the runtime of Objective-C and the module for the debugger.
std::vector<std::string>
getSwiftLinkOptions(const settings::Table &archTable, const std::string &arch,
                    bool ownSources, const std::vector<std::string> &command);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_H
