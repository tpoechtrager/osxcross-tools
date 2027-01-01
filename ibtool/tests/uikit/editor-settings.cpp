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
#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

TEST("canvas locations of objects of a XIB change nothing") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    compareData("ios/canvas-locations.xib", "iphone", target);
}

TEST("the device and the text size of the editor change nothing") {
  for (const char *target : {"12.0", "13.0", "17.0"}) {
    compareData("ios/editor-settings.xib", "iphone", target);
    compareData("ios/mac-device.storyboard", "iphone", target);
  }
}

// The size of a Mac in landscape was not measured.
TEST("a Mac in landscape is refused for a storyboard") {
  std::string text = harness::readData("ios/mac-device.storyboard");
  const std::string part = "id=\"mac\"";
  const size_t at = text.find(part);
  REQUIRE(at != std::string::npos);
  text.insert(at + part.size(), " orientation=\"landscape\"");
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "of <device>");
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
