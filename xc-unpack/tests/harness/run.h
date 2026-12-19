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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_TESTS_HARNESS_RUN_H
#define XC_UNPACK_TESTS_HARNESS_RUN_H

// Running xc-unpack in the test process, and reading the test data.

#include <string>
#include <vector>

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

// Runs the program with its output in memory. 'terminal': the program takes
// the error stream for a terminal that understands ANSI escape sequences.
Result runTool(const std::vector<std::string> &args, bool terminal = false);

// The path of a file of the test data (tests/scripts/gen-fixtures.py).
std::string dataFile(const std::string &name);

// The content of a file of the test data; ends the test if it is missing.
std::string readData(const std::string &name);

// True if the file of the test data exists.
bool hasData(const std::string &name);

// The lines of a text.
std::vector<std::string> splitLines(const std::string &text);

// The fields of a line, separated by tabs.
std::vector<std::string> splitTabs(const std::string &line);

// The digest of the bytes as lower case hexadecimal text.
std::string sha256Hex(const std::string &bytes);
std::string sha1Hex(const std::string &bytes);

} // namespace harness

#endif // XC_UNPACK_TESTS_HARNESS_RUN_H
