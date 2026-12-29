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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SCHEME_ACTIONS_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SCHEME_ACTIONS_H

// The scripts that a scheme runs before and after its build action
// (PreActions and PostActions). As measured with Xcode 27.3, all scripts of
// a list run, also after one failed, and one that fails fails the action.
// Pre-actions run before the build is planned, post-actions only after a
// successful action, for build and clean alike.

#include <ostream>
#include <string>
#include <vector>

#include "plan/script-tools.h"
#include "program/selection.h"
#include "project/container.h"

namespace program {

struct SchemeActionOptions {
  std::string action; // "build", "clean" or "analyze"
  bool quiet = false;
  // Only print the actions.
  bool dryRun = false;
  // The tools that the scripts get in PATH.
  plan::ScriptTools scriptTools;
};

// Runs the pre-actions, or with post the post-actions, of the scheme of the
// selection, if it has one. The titles of the scripts that failed are added
// to failures; false if there are some.
bool runSchemeActions(const project::Container &container,
                      const Selection &selection, bool post,
                      const SchemeActionOptions &options, std::ostream &out,
                      std::vector<std::string> &failures);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SCHEME_ACTIONS_H
