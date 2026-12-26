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

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_PROGRAM_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_PROGRAM_H

// Runs the codesign binary that tests/Makefile builds (tests/obj/codesign)
// in the temporary directory of the test.

#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

// Runs codesign with the arguments; 'env' adds "NAME=value" entries to a
// minimal environment.
// 'input' is written to the standard input.
ut::RunResult runCodesign(const std::vector<std::string> &args,
                          const std::vector<std::string> &env =
                              std::vector<std::string>(),
                          const std::string &input = std::string());

// Copies macho/<name> into the temporary directory as 'as' (default: the
// name) and returns its path.
std::string copyMachO(const std::string &name,
                      const std::string &as = std::string());

// The same for the disk image dmg/<name>.
std::string copyDiskImage(const std::string &name,
                          const std::string &as = std::string());

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_PROGRAM_H
