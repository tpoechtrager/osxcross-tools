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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_TESTS_HARNESS_RUN_NOTARYTOOL_H
#define OSXCROSS_NOTARYTOOL_TESTS_HARNESS_RUN_NOTARYTOOL_H

#include <string>
#include <vector>

#include "program/program.h"

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

// Runs notarytool in the test process.
Result runNotarytool(const std::vector<std::string> &args,
                     const program::Environment &environment =
                         program::Environment());

} // namespace harness

#endif // OSXCROSS_NOTARYTOOL_TESTS_HARNESS_RUN_NOTARYTOOL_H
