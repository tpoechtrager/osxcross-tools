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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XCTESTRUN_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XCTESTRUN_H

// The .xctestrun file that build-for-testing writes next to the products,
// with the keys and values of Xcode 27.3 for macOS. It tells a later test
// run where the test bundles and their hosts are. Code coverage
// information is not written.

#include <string>
#include <vector>

#include "exec/executor.h"
#include "program/selection.h"

namespace program {

// One file for each test plan of the selection. False with a message if a
// file cannot be written.
bool writeXCTestRunFiles(const Selection &selection,
                         const std::vector<exec::Target> &targets,
                         std::vector<std::string> &warnings,
                         std::string &error);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_XCTESTRUN_H
