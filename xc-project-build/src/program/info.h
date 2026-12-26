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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_INFO_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_INFO_H

// The options that only print something and need no project: -version,
// -showsdks, in the form of Apple's xcodebuild.

#include <string>
#include <vector>

#include "program/options.h"

namespace program {

// Runs -version or -showsdks, -version first. -help and -usage are handled
// by the caller. False if neither is given; status is then unchanged.
bool runInfoOption(const Options &options, int &status);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_INFO_H
