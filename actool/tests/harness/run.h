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
 *  exception for OpenSSL; see actool/COPYING.                          *
 ***********************************************************************/

#ifndef ACTOOL_TESTS_HARNESS_RUN_H
#define ACTOOL_TESTS_HARNESS_RUN_H

// Running actool in the test process.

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

} // namespace harness

#endif // ACTOOL_TESTS_HARNESS_RUN_H
