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

#include "documents.h"
#include "harness/compare.h"
#include "harness/run.h"
#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles the document for each target and compares.
void compare(const TestDocument &row,
             const std::vector<const char *> &later = {}) {
  std::vector<const char *> targets =
      row.ios ? std::vector<const char *>{"12.0", "13.0", "17.0"}
              : std::vector<const char *>{"10.13", "14.0", "15.0"};
  // A safe area and table styles other than plain are refused below macOS
  // 11.0.
  if (std::string(row.path) == "windows/guides.xib" ||
      std::string(row.path) == "windows/tablestyles.xib" ||
      std::string(row.path) == "windows/tablewidths.xib" ||
      std::string(row.path) == "windows/tablefractions.xib" ||
      std::string(row.path) == "windows/tableresize.xib" ||
      std::string(row.path) == "windows/tablefill.xib" ||
      std::string(row.path) == "windows/tableborderless.xib" ||
      std::string(row.path) == "windows/tablecheckboxes.xib" ||
      std::string(row.path) == "windows/tableexact.xib" ||
      std::string(row.path) == "windows/prototypecommon.xib" ||
      std::string(row.path) == "windows/tablescrollers.xib" ||
      std::string(row.path) == "windows/prototypestyles.xib" ||
      std::string(row.path) == "windows/prototypefractions.xib" ||
      std::string(row.path) == "windows/prototypeheights.xib" ||
      std::string(row.path) == "windows/outlines.xib")
    targets.erase(targets.begin());
  if (!later.empty())
    targets = later;
  const char *const device = row.ios ? "iphone" : "mac";
  for (const char *target : targets) {
    const std::string reference =
        std::string(row.reference) + "@" + target + ".txt";
    ut::Context context(reference);
    const std::string document = row.path;
    const std::string input = ut::tmpDir() + "/in/Base.lproj/" +
                              document.substr(document.find('/') + 1);
    const std::string output = ut::tmpDir() + "/" + reference + "/Base.lproj";
    REQUIRE(ut::writeFile(input, harness::readData(row.path)));
    REQUIRE(ut::writeFile(output + "/.keep", ""));
    ut::removeAll(output + "/.keep");

    const harness::Result result = harness::runTool(
        {"--module", "App", "--target-device", device,
         "--minimum-deployment-target", target,
         row.storyboard ? "--compilation-directory" : "--compile",
         row.storyboard ? output : output + "/menu.nib", input});
    CHECK_EQ(result.status, 0);
    std::string text;
    REQUIRE(harness::writeProductsText(output, text,
                                      /*reference=*/false));
    CHECK_EQ(text, harness::readData(reference));
  }
}

} // unnamed namespace

TEST("documents that need a later iOS give Apple's output") {
  // The appearance of a tab bar is refused below iOS 13.0, symbols in a bar
  // below 14.0.
  compare({"ios/tab-appearance.storyboard", "ios/tab-appearance-storyboard",
           true, true},
          {"13.0", "17.0"});
  compare({"ios/bar-symbols.storyboard", "ios/bar-symbols-storyboard", true,
           true},
          {"17.0"});
  // Not in TestDocuments: nobody reads what is in a scene that is left out, so
  // a change of it changes nothing.
  compare({"ios/unreached-scenes.storyboard", "ios/unreached-scenes-storyboard",
           true, true});
}

TEST("orders of constraints between two views give Apple's output") {
  // Not in TestDocuments: it is made of random probes, whose frames and
  // attributes mostly change nothing or only the place of a view.
  compare({"windows/constraintties.xib", "windows/constraintties-xib", false,
           false});
}

TEST("views in storyboards of macOS give Apple's output") {
  // Not in TestDocuments: they repeat the views of the XIBs there.
  compare({"windows/view-fields.storyboard",
           "windows/view-fields-storyboard", true, false});
  compare({"windows/view-containers.storyboard",
           "windows/view-containers-storyboard", true, false});
  // Its safe area is refused below macOS 11.0.
  compare({"windows/view-classes.storyboard",
           "windows/view-classes-storyboard", true, false},
          {"14.0", "15.0"});
}

TEST("a File's Owner of the class NSObject gives Apple's output") {
  compare({"windows/owner.xib", "windows/owner-xib", false, false});
}

TEST("the documents of tests/data give Apple's output") {
  for (const TestDocument &document : TestDocuments)
    if (harness::readData(document.path).find(OnlyFromIos15) ==
        std::string::npos)
      compare(document);
    else
      compare(document, {"15.0", "17.0", "26.0"});
}
