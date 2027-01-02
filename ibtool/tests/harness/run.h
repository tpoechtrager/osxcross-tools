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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_RUN_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_RUN_H

// Running ibtool in the test process.

#include <string>
#include <vector>

// The editor of a document of iOS, without which ibtool refuses it.
#define IOS_DEPENDENCIES                                                       \
  "<dependencies><plugIn identifier="                                          \
  "\"com.apple.InterfaceBuilder.IBCocoaTouchPlugin\" version=\"24063\"/>"      \
  "</dependencies>"

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

Result runTool(const std::vector<std::string> &args);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_RUN_H
