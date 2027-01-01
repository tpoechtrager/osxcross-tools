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

// What the editor keeps in a document for itself.

#include <string>

#include "compare-data.h"
#include "document/design-names.h"
#include "test-framework/test.h"

TEST("canvas locations of objects of a XIB change nothing") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    compareData("ios/canvas-locations.xib", "iphone", target);
}

// It was not measured on macOS.
TEST("a canvas location of a scroll view counts for iOS only") {
  for (const char *runtime : {"iOS.CocoaTouch", "MacOSX.Cocoa"}) {
    document::Problems problems;
    document::Document document;
    REQUIRE(document.parse(
        util::toBytes("<document targetRuntime=\"" + std::string(runtime) +
                      "\"><objects><scrollView id=\"s\">"
                      "<point key=\"canvasLocation\" x=\"1\" y=\"2\"/>"
                      "</scrollView></objects></document>"),
        problems));
    const document::Node &view =
        *document.getRoot().getChildren()[0]->getChildren()[0];
    ut::Context context(runtime);
    CHECK_EQ(document::isDesignElement(*view.getChildren()[0]),
             std::string(runtime) == "iOS.CocoaTouch");
  }
}
