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

// Builds that would leave something out say so: an error before the first
// step when the product would be missing or not work, else a warning.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir("unsupported"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("a product type that cannot be built is an error") {
  const ut::RunResult result = runIn({"-target", "UITests"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: the product type "
                 "'com.apple.product-type.bundle.ui-testing' is not supported "
                 "(in target 'UITests' from project 'unsupported')\n");
  CHECK(!ut::pathExists(harness::projectDir("unsupported") + "/build"));
}

TEST("a legacy target is an error") {
  const ut::RunResult result = runIn({"-target", "Make"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: legacy targets, which run an external "
                             "build tool, are not supported (in target "
                             "'Make' from project 'unsupported')\n");
}
