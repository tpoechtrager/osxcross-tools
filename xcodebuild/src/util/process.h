/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_UTIL_PROCESS_H
#define OSXCROSS_XCODEBUILD_UTIL_PROCESS_H

// Running other programs.

#include <string>
#include <vector>

namespace util {

// Runs args[0], found in PATH if it has no '/', with the environment of
// this process, and returns its standard output in output. Standard error
// goes to /dev/null. exitCode is the exit code, or -1 if the program could
// not be started or was ended by a signal. False if the program could not
// be started.
bool captureOutput(const std::vector<std::string> &args, std::string &output,
                   int &exitCode);

} // namespace util

#endif // OSXCROSS_XCODEBUILD_UTIL_PROCESS_H
