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

// Constraints to the layout guides of a controller.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("only the edges of a layout guide can be constrained") {
  std::string text = harness::readData("ios/layout-guides.storyboard");
  const std::string edge = "secondAttribute=\"bottom\"";
  const size_t at = text.find(edge, text.find("secondItem=\"tg\""));
  REQUIRE(at != std::string::npos);
  text.replace(at, edge.size(), "secondAttribute=\"centerY\"");
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is not of a supported kind");
}

TEST("a constraint to a guide that no controller has is refused") {
  std::string text =
      harness::readData("ios/layout-guide-constraints.storyboard");
  const std::string guide =
      "<viewControllerLayoutGuide type=\"top\" id=\"xEE-zb-7e0\"/>";
  const size_t at = text.find(guide);
  REQUIRE(at != std::string::npos);
  text.replace(at, guide.size(),
               "<viewControllerLayoutGuide type=\"top\" id=\"other\"/>");
  const harness::Result result = harness::compile(
      "x.storyboard", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "<constraint>");
}

// Apple's ibtool writes the same for it with and without the attribute.
TEST("a storyboard without useTraitCollections gives the same output") {
  std::string text = harness::readData("ios/layout-guides.storyboard");
  const std::string part = " useTraitCollections=\"YES\"";
  const size_t at = text.find(part);
  REQUIRE(at != std::string::npos);
  std::string without = text;
  without.erase(at, part.size());
  harness::checkSameOutput(text, without);
}
