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

#include <iostream>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/standard-output.h"
#include "program/program.h"

int main(int argc, char **argv) {
  platform::initialize(argc, argv);
  program::Environment environment;
  environment.isTerminal = platform::isTerminal(1);
  return util::finishStandardOutput(
      "notarytool",
      program::run(std::vector<std::string>(argv + 1, argv + argc),
                   std::cout, std::cerr, environment));
}
