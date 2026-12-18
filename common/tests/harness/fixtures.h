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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_FIXTURES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_FIXTURES_H

// The test data that scripts/gen-fixtures.py writes: a directory with
// manifest.txt, <name>.in and <name>.out for each case.

#include <cstdint>
#include <string>
#include <vector>

namespace harness {

struct Case {
  Case() : ok(false) {}

  std::string name;
  std::string format;
  bool ok;                      // the reference decoder accepted the input
  std::vector<uint8_t> input;
  std::vector<uint8_t> expected; // the output of the reference decoder
};

// Loads all cases of <data>/<directory>; ends the test if there are none.
std::vector<Case> loadCases(const std::string &directory);

// The file as bytes; ends the test if it cannot be read.
std::vector<uint8_t> loadFile(const std::string &path);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_FIXTURES_H
