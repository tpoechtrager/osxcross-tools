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

// Controls: what is refused, and texts that are written in another way.

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::change;
using harness::compile;
using harness::readData;

namespace {

const std::vector<std::string> Options = {"--minimum-deployment-target",
                                          "14.0"};

// The NIB of a document with controls, which has to compile.
std::string compileControls(const std::string &document) {
  const harness::Result result =
      compile("controls.xib", document, Options);
  CHECK_EQ(result.out, "");
  REQUIRE(result.status == 0);
  std::string nib;
  REQUIRE(ut::readFile(ut::tmpDir() + "/out/menu.nib", nib));
  return nib;
}

void checkRefused(const std::string &document, const char *message) {
  const harness::Result result =
      compile("controls.xib", document, Options);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "document.errors");
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

// Apple's tool gives the same output for all three (measured 2026-12-31).
TEST("a title of a selected item as a string element") {
  const std::string document = readData("windows/controls.xib");
  const std::string from = "<menuItem title=\"One\" state=\"on\" "
                           "id=\"itm-11\">";
  const std::string original = compileControls(document);
  for (const char *title :
       {"<string key=\"title\">One</string>",
        "<string key=\"title\" base64-UTF8=\"YES\">T25l</string>"}) {
    ut::Context context(title);
    const std::string item =
        std::string("<menuItem state=\"on\" id=\"itm-11\">") + title;
    CHECK(compileControls(change(document, from, item)) == original);
  }
}

TEST("a pop-up item with a submenu is refused") {
  const std::string document = readData("windows/controls.xib");
  checkRefused(change(document, "<menuItem title=\"Two\" tag=\"1\" "
                                "id=\"itm-12\"/>",
                      "<menuItem title=\"Two\" id=\"itm-12\"><menu "
                      "key=\"submenu\" title=\"More\" id=\"sub-1\"><items>"
                      "<menuItem title=\"Child\" id=\"sub-2\"/></items>"
                      "</menu></menuItem>"),
               "cannot have a submenu");
}
