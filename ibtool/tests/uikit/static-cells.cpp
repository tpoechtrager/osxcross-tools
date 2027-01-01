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

TEST("a controller and a recognizer of equal static actions are refused") {
  std::string text = harness::readData("ios/static-order.storyboard");
  const size_t at = text.find("selector=\"same:\" destination=\"");
  REQUIRE(at != std::string::npos);
  const size_t from = text.find("destination=\"", at) + 13;
  text.replace(from, text.find('"', from) - from, "vc0");
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "differ only in the object outside");
}

TEST("outlet collections in a view with static cells are refused") {
  checkRefused("<outlet property=\"lab\" destination=\"l1\" id=\"o3\"/>",
               "<outletCollection property=\"labs\" destination=\"l1\" "
               "id=\"o3\"/>",
               "in a view with static cells");
}
