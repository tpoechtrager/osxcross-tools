/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// The documents in tests/data/ give the output of Apple's ibtool 27.3, which
// stands beside them as text (tests/obj/nib-text of its output folder).

#include <vector>

#include "harness/compare.h"
#include "harness/run.h"
#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Row {
  const char *document, *reference;
  bool storyboard;
};

// Compiles the document for each target and compares.
void compare(const Row &row, const char *device,
             const std::vector<const char *> &targets) {
  for (const char *target : targets) {
    const std::string reference =
        std::string(row.reference) + "@" + target + ".txt";
    ut::Context context(reference);
    const std::string document = row.document;
    const std::string input = ut::tmpDir() + "/in/Base.lproj/" +
                              document.substr(document.find('/') + 1);
    const std::string output = ut::tmpDir() + "/" + reference + "/Base.lproj";
    REQUIRE(ut::writeFile(input, harness::readData(row.document)));
    REQUIRE(ut::writeFile(output + "/.keep", ""));
    ut::removeAll(output + "/.keep");

    const harness::Result result = harness::runTool(
        {"--module", "App", "--target-device", device,
         "--minimum-deployment-target", target,
         row.storyboard ? "--compilation-directory" : "--compile",
         row.storyboard ? output : output + "/menu.nib", input});
    CHECK_EQ(result.status, 0);
    std::string text;
    REQUIRE(harness::writeProductsText(output, text));
    CHECK_EQ(text, harness::readData(reference));
  }
}

} // unnamed namespace

TEST("the documents of tests/data give Apple's output") {
  const Row rows[] = {
      {"menus/menu.xib", "menus/menu-xib", false},
      {"menus/main.storyboard", "menus/main-storyboard", true},
      {"menus/submenus.storyboard", "menus/submenus-storyboard", true},
  };
  for (const Row &row : rows)
    compare(row, "mac", {"10.13", "14.0", "15.0"});
}

TEST("the launch screens of tests/data give Apple's output") {
  const Row rows[] = {
      {"launch/safearea.storyboard", "launch/safearea-storyboard", true},
      {"launch/guides.storyboard", "launch/guides-storyboard", true},
      {"launch/named.storyboard", "launch/named-storyboard", true},
      {"launch/colors.storyboard", "launch/colors-storyboard", true},
      {"launch/shared.storyboard", "launch/shared-storyboard", true},
  };
  for (const Row &row : rows)
    compare(row, "iphone", {"12.0", "13.0", "17.0"});
}
