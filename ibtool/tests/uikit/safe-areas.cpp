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

// Safe area guides without safe areas, and margins of list controllers.

#include <string>

#include "compare-data.h"
#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// The text with 'part' replaced is refused.
void checkRefused(const char *file, const std::string &part,
                  const std::string &replacement, const char *message) {
  std::string text = harness::readData(file);
  const size_t at = text.find(part);
  REQUIRE(at != std::string::npos);
  text.replace(at, part.size(), replacement);
  const std::string path = file;
  const harness::Result result = harness::compile(
      "x" + path.substr(path.rfind('.')), text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

TEST("safe area guides without safe areas give Apple's output") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    compareData("ios/unused-safe-areas.xib", "iphone", target);
}

TEST("preserved margins of table and collection views give Apple's output") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    for (const char *file :
         {"ios/list-margins.storyboard", "ios/preserved-margins.storyboard",
          "ios/preserved-margins.xib"})
      compareData(file, "iphone", target);
}

// Only views were measured.
TEST("a safe area guide of a reusable view needs safe areas") {
  std::string text = harness::readData("ios/unused-safe-areas.xib");
  const size_t at = text.find("</objects>");
  REQUIRE(at != std::string::npos);
  text.insert(at, "<collectionReusableView id=\"s\">"
                  "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"393\" "
                  "height=\"852\"/>"
                  "<viewLayoutGuide key=\"safeArea\" id=\"sg\"/>"
                  "</collectionReusableView>");
  const harness::Result result = harness::compile(
      "x.xib", text,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  ut::Context context(result.out);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "needs a safe area");
}

TEST("other margins of a table view are refused") {
  for (const char *attribute : {"layoutMarginsFollowReadableWidth=\"YES\""})
    checkRefused("ios/list-margins.storyboard",
                 "insetsLayoutMarginsFromSafeArea=\"NO\"", attribute,
                 "with layout margins");
  checkRefused("ios/list-margins.storyboard", "</tableView>",
               "<edgeInsets key=\"layoutMargins\" top=\"1\" left=\"2\" "
               "bottom=\"3\" right=\"4\"/></tableView>",
               "with layout margins");
}
