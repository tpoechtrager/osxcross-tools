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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_EXTERNAL_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_EXTERNAL_H

// The run of a step of an external program (plan::ExternalRun). The program
// writes into a private directory. What it wrote is checked and then copied
// to the products. Outside of the private directory only single files are
// removed, those that a manifest lists.

#include <functional>
#include <string>
#include <vector>

#include "plan/plan.h"

namespace exec {


// Whether path is in dir and no link lies between them.
bool isReallyIn(const std::string &path, const std::string &dir);

// Before a run: removes what the last run published and empties the private
// directory, which has to be in tempDir. False with a message on failure.
// isOtherOutput: whether another step of the build writes the path.
bool prepareExternalRun(const plan::Step &step, const std::string &tempDir,
                        const std::function<bool(const std::string &)>
                            &isOtherOutput,
                        std::string &error);

// Keeps the lines of the output that name what was left out, in
// plan::ExternalRun::leftOut.
void writeLeftOut(const std::string &path, const std::string &output);

// After a run that ended with 0: checks what the program wrote and publishes
// it. Nothing is published if a check fails.
bool finishExternalRun(const plan::Step &step,
                       const std::function<bool(const std::string &)>
                           &isOtherOutput,
                       std::string &error);

// The files that the last run of the step published.
std::vector<std::string> getPublishedFiles(const plan::Step &step);

// False if a published file or the manifest is gone.
bool hasPublishedFiles(const plan::Step &step);

// Removes the directories above a removed file that are compiled products or
// in one (.nib, .storyboardc) and empty.
void removeEmptyProductDirs(const std::string &path);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_EXTERNAL_H
