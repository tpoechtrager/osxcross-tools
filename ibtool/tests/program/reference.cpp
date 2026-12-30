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

#include "harness/compare.h"
#include "harness/run.h"
#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("the documents of tests/data give Apple's output") {
  const struct {
    const char *document, *reference;
    bool storyboard;
  } rows[] = {
      {"menus/menu.xib", "menus/menu-xib", false},
      {"menus/main.storyboard", "menus/main-storyboard", true},
      {"menus/submenus.storyboard", "menus/submenus-storyboard", true},
  };
  for (const auto &row : rows)
    for (const char *target : {"10.13", "14.0", "15.0"}) {
      const std::string reference =
          std::string(row.reference) + "@" + target + ".txt";
      ut::Context context(reference);
      const std::string input = ut::tmpDir() + "/in/Base.lproj/" +
                                std::string(row.document).substr(6);
      const std::string output = ut::tmpDir() + "/" + reference + "/Base.lproj";
      REQUIRE(ut::writeFile(input, harness::readData(row.document)));
      REQUIRE(ut::writeFile(output + "/.keep", ""));
      ut::removeAll(output + "/.keep");

      const harness::Result result = harness::runTool(
          {"--module", "App", "--target-device", "mac",
           "--minimum-deployment-target", target,
           row.storyboard ? "--compilation-directory" : "--compile",
           row.storyboard ? output : output + "/menu.nib", input});
      CHECK_EQ(result.status, 0);
      std::string text;
      REQUIRE(harness::writeProductsText(output, text));
      CHECK_EQ(text, harness::readData(reference));
    }
}
