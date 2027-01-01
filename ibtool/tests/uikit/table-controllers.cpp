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

// What the program refuses about table and collection view controllers.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles the storyboard with the two controllers after replacing the first
// 'part' with 'other'.
void checkRefused(const std::string &part, const std::string &other,
                  const char *message) {
  std::string text = harness::readData("ios/table-controllers.storyboard");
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

TEST("a refresh control is only what Interface Builder writes") {
  checkRefused("enabled=\"NO\"", "enabled=\"YES\"", "\"enabled\"");
  checkRefused("key=\"refreshControl\"", "key=\"other\"",
               "<refreshControl key=\"other\">");
  checkRefused("id=\"rc\">",
               "id=\"rc\"><rect key=\"frame\" x=\"0\" y=\"0\" width=\"10\" "
               "height=\"10\"/>",
               "with another frame");
  checkRefused("id=\"rc\">",
               "id=\"rc\"><color key=\"tintColor\" red=\"1\" green=\"0\" "
               "blue=\"0\" alpha=\"1\" colorSpace=\"custom\" "
               "customColorSpace=\"sRGB\"/>",
               "with a color");
}

TEST("a table view controller has a table view and no layout guides") {
  checkRefused("</tableViewController>",
               "<layoutGuides/></tableViewController>", "layoutGuides");
  checkRefused("<tableView key=\"view\"", "<tableView key=\"other\"",
               "without a view with an id");
  checkRefused("dataMode=\"prototypes\"", "dataMode=\"other\"",
               "\"dataMode\"");
}

// Apple's ibtool writes the same for it with and without the element.
TEST("an empty list of sections beside prototypes changes nothing") {
  const std::string text =
      harness::readData("ios/table-controllers.storyboard");
  const size_t at = text.find("</tableView>");
  REQUIRE(at != std::string::npos);
  std::string with = text;
  with.insert(at, "<sections/>");
  harness::checkSameOutput(text, with);
}
