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

#include <map>
#include <ostream>
#include <string>
#include <vector>

#include "exec/build-directory.h"
#include "plan/plan.h"
#include "plan/script-tools.h"
#include "settings/table.h"

namespace exec {

// A target of the build with the steps that build it.
struct Target {
  std::string name;
  std::string projectName;
  settings::Table table; // the settings of the target
  std::vector<plan::Step> steps;
  // What clean runs before it removes the outputs: the build tool of a
  // legacy target.
  std::vector<plan::Step> cleanSteps;
  std::vector<size_t> dependencies; // indexes of the targets it needs
  // Xcode's warnings about the target, which the log shows at the end.
  std::vector<std::string> warnings;
};

// The steps of one kind that ran and succeeded, for
// -showBuildTimingSummary.
struct Timing {
  int tasks = 0;
  double seconds = 0; // the sum of their run times
};

struct Options {
  Options() : jobs(1), codesign("codesign"), quiet(false), timings(nullptr) {}

  int jobs; // how many programs run at the same time
  // The program that signs, for the "codesign" of the plan.
  std::string codesign;
  // Print only what the commands print, warnings and errors.
  bool quiet;
  // If set, runBuild() adds to it, by the kind of the step.
  std::map<std::string, Timing> *timings;
  // The tools that the scripts get in PATH.
  plan::ScriptTools scriptTools;
};

// Runs the steps of the targets, which are in build order. The steps that
// run are printed to out as Apple's log shows them, followed by what their
// command printed. With quiet, the steps themselves are left out. Returns
// the lines of the steps that failed, in the form of the list after
// "** BUILD FAILED **"; empty if the build succeeded. After a failure, only
// steps that compile a source start.
std::vector<std::string> runBuild(const std::vector<Target> &targets,
                                  const Options &options, std::ostream &out);

// Runs the cleanSteps of the targets one after the other, printed like the
// steps of a build. False if one fails.
bool runCleanSteps(const std::vector<Target> &targets, const Options &options,
                   std::ostream &out);

// Creates the build directories of the targets, with the mark that
// cleanBuild() looks for (src/exec/build-directory.h), and locks the OBJROOTs.
// Call it before runBuild(). False with a message if a directory cannot be
// created or is locked. With archives, what an earlier archive installed is
// removed (src/exec/install.h).
bool prepareBuild(const std::vector<Target> &targets, bool archives,
                  BuildLock &lock, std::string &error);

// Removes what a build made. Without a scheme, the build directories go as
// a whole, as Apple's xcodebuild removes build/ (measured with -alltargets
// clean). With a scheme, they stay without the outputs of the steps and the
// directory of each target's intermediate files (TARGET_TEMP_DIR). Outputs
// outside of the build directories always stay. referencedFiles are the
// files and folders that the projects list.
//
// False with a message, and nothing is removed, if one of the build
// directories is not marked as created by a build, if a directory to remove
// is a source or has one in it, or if a build is running in an OBJROOT.
// Xcode needs no mark in the DerivedData directory of a scheme; this does.
bool cleanBuild(const std::vector<Target> &targets,
                const std::vector<std::string> &referencedFiles,
                bool withScheme, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_EXECUTOR_H
