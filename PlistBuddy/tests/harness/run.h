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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#ifndef PLISTBUDDY_TESTS_HARNESS_RUN_H
#define PLISTBUDDY_TESTS_HARNESS_RUN_H

// Running PlistBuddy in the test process.

#include <string>
#include <vector>

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

Result runTool(const std::vector<std::string> &args,
               const std::string &input = std::string());

// A property list document around 'body'.
std::string wrap(const std::string &body);

// Files in the temporary directory of the test.
std::string path(const std::string &name);
std::string write(const std::string &name, const std::string &content);
std::string read(const std::string &file);

struct Run {
  Run() : status(-1) {}

  int status;
  std::string out;
  std::string err;
  std::string file; // the content afterwards
};

// Runs the commands on a file with 'content'.
Run runCommands(const std::vector<std::string> &commands,
                const std::string &content);

} // namespace harness

#endif // PLISTBUDDY_TESTS_HARNESS_RUN_H
