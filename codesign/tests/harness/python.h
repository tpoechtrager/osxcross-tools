/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_PYTHON_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_PYTHON_H

// Python 3 as an independent reference (plistlib, hashlib) and for the
// signature checker tests/scripts/csverify.py. The tests that need it are
// skipped without it.

#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

// The path of python3 in PATH or /usr/bin, /usr/local/bin; ends the test as
// skipped if there is none.
std::string requirePython();

// Runs python3 -I with the script text and the arguments, in ut::tmpDir().
// Ends the test with a failure unless it exits with 0.
ut::RunResult runPython(const std::string &script,
                        const std::vector<std::string> &args =
                            std::vector<std::string>());

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_PYTHON_H
