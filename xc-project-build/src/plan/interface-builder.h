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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_INTERFACE_BUILDER_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_INTERFACE_BUILDER_H

// The steps that compile XIB and storyboard files with an ibtool that has
// the command line of Apple's, as Xcode 27.3 calls it.

#include <string>
#include <utility>
#include <vector>

#include "plan/external-tools.h"
#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

// A .xib or .storyboard file.
struct InterfaceFile {
  std::string source;
  std::string lproj; // its folder, such as "Base.lproj"; may be empty
  bool storyboard = false;
  // The .strings files that localize it in other languages: the language and
  // the file.
  std::vector<std::pair<std::string, std::string>> strings;
};

// The --target-device values of a target, as Xcode passes them.
std::vector<std::string> getTargetDevices(const settings::Table &table);

// True for the platforms whose ibtool command lines are known: macOS,
// including Mac Catalyst, and iOS with its simulator.
bool hasInterfaceCompiler(const settings::Table &table);

// The IBC_ and IBSC_ settings of a target that are not passed to ibtool.
std::vector<std::string>
getIgnoredInterfaceSettings(const settings::Table &table);

// The path in the bundle of what is compiled from a file, without the path of
// the resources folder, such as "Base.lproj/Main.nib".
std::string getCompiledName(const InterfaceFile &file);

// The step that compiles a file. A XIB is published to the resources folder;
// a storyboard is linked later.
Step planInterfaceCompile(const InterfaceFile &file,
                          const settings::Table &table,
                          const ExternalProgram &program,
                          const std::string &resources);

// The step that links all storyboards of a target into the resources folder.
// compiles are their compile steps and files those of them.
Step planStoryboardLink(const std::vector<InterfaceFile> &files,
                        const std::vector<Step> &compiles,
                        const settings::Table &table,
                        const ExternalProgram &program,
                        const std::string &resources);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_INTERFACE_BUILDER_H
