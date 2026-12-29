/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_TEST_PLAN_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_TEST_PLAN_H

// What the test action of a scheme tests: its test plan files
// (.xctestplan), else the testables of the scheme itself.

#include <string>
#include <utility>
#include <vector>

#include "project/scheme.h"

namespace program {

struct TestConfiguration {
  std::string name;
  std::vector<std::string> arguments;
  std::vector<std::pair<std::string, std::string>> environment;
  bool timeoutsEnabled = false;
};

struct TestPlan {
  // Of the plan file, else the scheme's name if Xcode creates a plan for
  // the scheme, else empty.
  std::string name;
  bool fromFile = false;
  std::vector<TestConfiguration> configurations;
  std::vector<project::Testable> targets; // without the disabled ones
};

// Reads the test plans of the scheme. What of them the .xctestrun file does
// not get is added to the warnings.
bool readTestPlans(const project::Scheme &scheme,
                   std::vector<TestPlan> &plans,
                   std::vector<std::string> &warnings, std::string &error);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_TEST_PLAN_H
