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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SWIFT_CHECK_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SWIFT_CHECK_H

#include <vector>

#include "exec/executor.h"

namespace program {

// The checks before a build for the targets with Swift sources: their
// settings (plan::getSwiftSettingErrors()) and a Swift compiler for each
// architecture that has some, that no Swift module comes from an XCFramework
// and from somewhere else, and that no two targets write the same file of one.
// Prints the errors to stdout; false if there are some.
bool checkSwift(const std::vector<exec::Target> &targets);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SWIFT_CHECK_H
