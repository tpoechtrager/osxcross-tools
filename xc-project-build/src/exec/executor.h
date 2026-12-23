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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_EXECUTOR_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_EXECUTOR_H

// Runs the steps of a build: in parallel where the steps do not depend on
// each other, and only the steps that are not up to date.
//
// A step depends on the steps of the targets that its target depends on,
// on the earlier steps that write one of its inputs or a directory above
// one of its inputs or outputs, and on the barriers of its target (see
// plan::Step). A step runs if it never ran, if its command changed, if an
// output is missing, if an input or a header of its .d file changed, if
// it always runs (scripts without outputs), or if it runs after changes
// and an earlier step of its target ran. What ran is recorded in the
// build directory (src/exec/state.h).

#include <ostream>
#include <string>
#include <vector>

#include "plan/plan.h"
#include "settings/table.h"

namespace exec {

// A target of the build with the steps that build it.
struct Target {
  std::string name;
  std::string projectName;
  settings::Table table; // the settings of the target
  std::vector<plan::Step> steps;
  std::vector<size_t> dependencies; // indexes of the targets it needs
  // Xcode's warnings about the target, which the log shows at the end.
  std::vector<std::string> warnings;
};

struct Options {
  Options() : jobs(1), codesign("codesign") {}

  int jobs; // how many programs run at the same time
  // The program that signs, for the "codesign" of the plan.
  std::string codesign;
};

// Runs the steps of the targets, which are in build order. The steps that
// run are printed to out as Apple's log shows them, followed by what their
// command printed. Returns the lines of the steps that failed, in the form
// of the list after "** BUILD FAILED **"; empty if the build succeeded.
// After a failure, only steps that compile a source start.
std::vector<std::string> runBuild(const std::vector<Target> &targets,
                                  const Options &options, std::ostream &out);

// Removes what the steps of the targets wrote: their outputs and the
// directory of each target's intermediate files (TARGET_TEMP_DIR). With
// buildDirectories, SYMROOT and OBJROOT go as a whole, as Apple's
// xcodebuild removes build/ for a clean without a scheme (measured with
// -alltargets clean); a scheme keeps them. False with a message if
// something cannot be removed, or if a directory to remove has the sources of
// a target in it. Outputs of scripts outside of SYMROOT and OBJROOT stay.
bool cleanBuild(const std::vector<Target> &targets, bool buildDirectories,
                std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_EXECUTOR_H
