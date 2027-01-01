/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Values of views that were measured in XIBs, here in the view of a controller
// of a storyboard. The storyboard is not among the documents of documents.h,
// whose changed values the tables of the XIBs describe.

#include <string>

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("named fonts, shrinking labels and tint colors in a controller's view") {
  for (const std::string target : {"12.0", "13.0", "17.0"}) {
    const harness::Result result = harness::compile(
        "controller-values.storyboard",
        harness::readData("ios/controller-values.storyboard"),
        {"--module", "App", "--target-device", "iphone",
         "--minimum-deployment-target", target});
    CHECK_EQ(result.status, 0);
    std::string text;
    REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", text,
                                       /*reference=*/false));
    CHECK_EQ(text, harness::readData("ios/controller-values-storyboard@" +
                                     target + ".txt"));
  }
}
