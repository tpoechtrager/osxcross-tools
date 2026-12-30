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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include <iostream>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/standard-output.h"
#include "program/program.h"

int main(int argc, char **argv) {
  platform::initialize(argc, argv);
#ifdef __APPLE__
  const char *const systemTool = "/usr/sbin/diskutil";
#else
  const char *const systemTool = "";
#endif
  return util::finishStandardOutput(
      "diskutil",
      program::run(std::vector<std::string>(argv + 1, argv + argc), systemTool,
                   std::cout, std::cerr));
}
