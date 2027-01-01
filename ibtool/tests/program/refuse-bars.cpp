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

// Bars and their items whose output is not known.

#include <string>
#include <vector>

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles the document of tests/data with 'from' replaced and expects the
// problem.
void checkRefused(const char *document, const std::string &from,
                  const std::string &to, const char *message,
                  const char *target = "17.0") {
  ut::Context context(to.empty() ? from : to);
  const harness::Result result = harness::compile(
      "x.storyboard",
      harness::change(harness::readData(document), from, to),
      {"--target-device", "iphone", "--minimum-deployment-target", target});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

TEST("a scene that nothing can reach is left out") {
  const std::string text = harness::readData("ios/bar-items.storyboard");
  const std::vector<std::string> options = {
      "--target-device", "iphone", "--minimum-deployment-target", "17.0"};
  const auto write = [&](const std::string &document) {
    const harness::Result result =
        harness::compile("x.storyboard", document, options);
    CHECK_EQ(result.status, 0);
    std::string products;
    REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", products,
                                       /*reference=*/false));
    return products;
  };
  const std::string without = write(text);
  CHECK_EQ(write(harness::change(
               text, "</scenes>",
               "<scene sceneID=\"out\"><objects><viewController "
               "id=\"orp-aa-aaa\" sceneMemberID=\"viewController\">"
               "<unknown/></viewController><placeholder "
               "placeholderIdentifier=\"IBFirstResponder\" id=\"orp-fr-aaa\" "
               "sceneMemberID=\"firstResponder\"/></objects></scene>"
               "</scenes>")),
           without);
}

TEST("items of bars that are not supported") {
  const char *const document = "ios/bar-items.storyboard";
  checkRefused(document, "systemItem=\"add\"", "systemItem=\"close\"",
               "\"close\"");
  checkRefused(document, "title=\"Items\"",
               "title=\"Items\" hidesBackButton=\"YES\"", "hidesBackButton");
  checkRefused(document, "prompt=\"Prompt\"", "prompt=\"\"", "\"prompt\"");
  checkRefused(document, "<toolbarItems>",
               "<toolbarItems><barButtonItem id=\"bad-aa-001\">"
               "<userDefinedRuntimeAttributes/></barButtonItem>",
               "<userDefinedRuntimeAttributes>");
  checkRefused(document, "<barButtonItem key=\"backBarButtonItem\"",
               "<leftBarButtonItems/><barButtonItem key=\"backBarButtonItem\"",
               "<leftBarButtonItems>");
  // A popover without the anchor that it was measured with.
  checkRefused(document, "popoverAnchorBarButtonItem=\"bar-it-004\"", "",
               "without its bar button as the anchor");
  checkRefused(document, "popoverAnchorBarButtonItem=\"bar-it-004\"",
               "popoverAnchorView=\"btn-aa-001\"",
               "without its bar button as the anchor");
}

TEST("bars that are not supported") {
  const char *const document = "ios/tab-items.storyboard";
  checkRefused(document, "itemPositioning=\"fill\"",
               "itemPositioning=\"centered\"", "\"centered\"");
  checkRefused(document, "key=\"selectedImageTintColor\"",
               "key=\"unselectedItemTintColor\"", "unselectedItemTintColor");
  checkRefused(document, "id=\"tab-it-004\">",
               "id=\"tab-it-004\"><inset key=\"imageInsets\" minX=\"1\" "
               "minY=\"2\" maxX=\"3\" maxY=\"4\"/>",
               "imageInsets");
  checkRefused(document, "</tabBar>",
               "</tabBar><toolbarItems><barButtonItem id=\"bad-aa-002\"/>"
               "</toolbarItems>",
               "of a tab bar controller is not supported");
  checkRefused(document, "badgeValue=\"3\"", "badgeValue=\"\"",
               "\"badgeValue\"");
  checkRefused("ios/tab-appearance.storyboard",
               "<tabBarAppearance key=\"standardAppearance\"/>",
               "<tabBarAppearance key=\"standardAppearance\" "
               "idiom=\"universal\"/>",
               "idiom");
  checkRefused("ios/tab-appearance.storyboard", "<tabBarAppearance",
               "<tabBarAppearance", "needs iOS 13.0", "12.0");
  checkRefused("ios/bar-symbols.storyboard", "<tabBarItem", "<tabBarItem",
               "\"catalog\"", "13.0");
}
