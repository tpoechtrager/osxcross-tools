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

// What the program refuses about static cells.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles the storyboard with static cells after replacing the first 'part'
// with 'other'.
void checkRefused(const std::string &part, const std::string &other,
                  const char *message) {
  std::string text = harness::readData("ios/static-cells.storyboard");
  const size_t at = text.find(part);
  REQUIRE(at != std::string::npos);
  text.replace(at, part.size(), other);
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(part + " -> " + other + "\n" + result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
  CHECK(result.out.find("Internal error") == std::string::npos);
}

} // unnamed namespace

TEST("static cells are only those of a table view controller") {
  checkRefused("key=\"view\"", "key=\"other\"", "without a view with an id");
  checkRefused("<sections>", "<sections></sections><sections>",
               "<sections>");
  checkRefused("<tableViewSection id=\"s4\">", "<tableViewSection>",
               "<tableViewSection>");
}

TEST("one object and one segue outside of static cells are known") {
  checkRefused("</subviews>",
               "<button opaque=\"NO\" id=\"b9\"><rect key=\"frame\" x=\"0\" "
               "y=\"0\" width=\"10\" height=\"10\"/><connections><segue "
               "destination=\"vc1\" kind=\"show\" id=\"sg9\"/></connections>"
               "</button></subviews>",
               "outside of a view with static cells");
}

TEST("a second object outside of static cells is refused") {
  std::string text = harness::readData("ios/static-cells.storyboard");
  const std::string part = "selector=\"tog:\" destination=\"vc0\"";
  text.replace(text.find(part), part.size(),
               "selector=\"tog:\" destination=\"g1\"");
  text.replace(text.find("</objects>"), 0,
               "<tapGestureRecognizer id=\"g1\"/>");
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "outside of a view with static cells");
}

TEST("outlet collections in a view with static cells are refused") {
  checkRefused("<outlet property=\"lab\" destination=\"l1\" id=\"o3\"/>",
               "<outletCollection property=\"labs\" destination=\"l1\" "
               "id=\"o3\"/>",
               "in a view with static cells");
}

TEST("equal connections of static cells are refused") {
  checkRefused("</subviews>",
               "<switch opaque=\"NO\" id=\"sw2\"><rect key=\"frame\" x=\"0\" "
               "y=\"0\" width=\"51\" height=\"31\"/><connections><action "
               "selector=\"tog:\" destination=\"vc0\" "
               "eventType=\"valueChanged\" id=\"a2\"/></connections></switch>"
               "</subviews>",
               "of equal objects that are not views");
}
