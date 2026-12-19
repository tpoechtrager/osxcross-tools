/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_PROGRAM_PROGRAM_H
#define XC_SDK_GEN_PROGRAM_PROGRAM_H

#include <string>
#include <vector>

#include "extract/find-installed.h"

namespace program {

const char *const Version = "0.1.0";

// Runs the program with the arguments after the program name. Returns the
// exit status: 0, 1 for an error while working and 2 for a mistake in the
// command line.
int run(const std::vector<std::string> &args);

// The same, with the decision whether the standard error is a terminal that
// shows a progress line, and whether it also understands escape sequences, so
// that the list of the SDKs is a table that is rewritten (run() asks the
// system), for the tests.
int run(const std::vector<std::string> &args, bool progressLine,
        bool ansi = false);

// The same, with the places where an installed Xcode is searched when there
// is no input (see extract/find-installed.h); 'search' is null if there is
// no search, which makes no input an error (run() searches on macOS only).
int run(const std::vector<std::string> &args, bool progressLine, bool ansi,
        const extract::SearchLocations *search);

} // namespace program

#endif // XC_SDK_GEN_PROGRAM_PROGRAM_H
