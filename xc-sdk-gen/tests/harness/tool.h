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

#ifndef XC_SDK_GEN_TESTS_HARNESS_TOOL_H
#define XC_SDK_GEN_TESTS_HARNESS_TOOL_H

// Running xc-sdk-gen in the test process, and looking at its output
// directories.

#include <string>
#include <vector>

#include "extract/find-installed.h"

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

// Runs the program in this process with the arguments and collects what it
// prints. 'progressLine' says whether the standard error is a terminal, 'ansi'
// whether it understands escape sequences. The arguments get --format xz in
// front, since the expectations of the tests are .tar.xz files; a --format in
// 'args' comes later and wins.
Result runTool(const std::vector<std::string> &args,
               bool progressLine = false, bool ansi = false);

// The same where an input is not needed: without one the installed Xcode is
// searched in 'search', as on macOS.
Result runToolSearching(const std::vector<std::string> &args,
                        const extract::SearchLocations &search);

// The names of the files in a directory, sorted; empty if there is none.
std::vector<std::string> filesIn(const std::string &dir);

// A name for a directory of the test that does not exist yet.
std::string freshDirectory(const std::string &name);

} // namespace harness

#endif // XC_SDK_GEN_TESTS_HARNESS_TOOL_H
