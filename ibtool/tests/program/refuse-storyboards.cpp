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

// Storyboards of macOS that are not supported.

#include <string>
#include <vector>

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles the document of tests/data/windows with 'from' replaced and expects
// the problem.
void checkRefused(const char *document, const std::string &from,
                  const std::string &to, const char *message) {
  ut::Context context(message);
  const harness::Result result = harness::compile(
      "x.storyboard",
      harness::change(harness::readData(document), from, to),
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

const char *const Template = "windows/template.storyboard";
const char *const Controllers = "windows/controllers.storyboard";

} // unnamed namespace

TEST("views that are not supported in storyboards of macOS") {
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<textView id=\"out\"/><view id=\"box-1\">",
               "<textView> is not supported in storyboards of macOS");
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<tableView id=\"out\"/><view id=\"box-1\">",
               "<tableView> is not supported in storyboards of macOS");
  // Also below a view of a scene.
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<view id=\"box-1\"><subviews><matrix id=\"out\"/></subviews>",
               "<matrix> is not supported in storyboards of macOS");
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<view id=\"box-1\"><userDefinedRuntimeAttributes>"
               "<userDefinedRuntimeAttribute type=\"boolean\" "
               "keyPath=\"on\" value=\"YES\"/>"
               "</userDefinedRuntimeAttributes>",
               "<userDefinedRuntimeAttributes> is not supported in "
               "storyboards of macOS");
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<view id=\"box-1\"><userDefinedRuntimeAttributes>"
               "<userDefinedRuntimeAttribute type=\"boolean\" "
               "keyPath=\"on\" value=\"YES\"/>"
               "</userDefinedRuntimeAttributes>",
               "needs runtime attributes");
  // A box gets an attribute that the document does not name as one.
  checkRefused("windows/view-containers.storyboard", "<box title=\"B\"",
               "<box title=\"B\" autoresizesSubviews=\"NO\"",
               "needs runtime attributes");
  checkRefused(Controllers, "<view id=\"box-1\">",
               "<popUpButton id=\"out\">"
               "<rect key=\"frame\" width=\"80\" height=\"25\"/>"
               "<popUpButtonCell key=\"cell\" type=\"push\" "
               "bezelStyle=\"rounded\" id=\"out-c\">"
               "<font key=\"font\" metaFont=\"menu\"/>"
               "<menu key=\"menu\" id=\"out-m\"/>"
               "</popUpButtonCell></popUpButton><view id=\"box-1\">",
               "without a selected item is not supported");
}

TEST("constraints of the view of a view controller") {
  const char *const document = "windows/view-classes.storyboard";
  const std::string untranslated =
      "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"cv-2\"";
  const std::string width = "firstAttribute=\"width\" constant=\"300\"";
  checkRefused(document, untranslated, "id=\"cv-2\"",
               "on its size that translates its autoresizing mask");
  checkRefused(document, width,
               "firstAttribute=\"width\" secondItem=\"cv-2\" "
               "secondAttribute=\"height\" multiplier=\"5:2\"",
               "between its width and height");
  checkRefused(document, width,
               "firstAttribute=\"width\" constant=\"200\" "
               "placeholder=\"YES\"",
               "placeholder constraint that the frames of the document do not "
               "meet");
}

TEST("a button as wide as the view of a view controller is refused") {
  const std::string text = harness::change(
      harness::readData("windows/view-classes.storyboard"), "id=\"but-1\"",
      "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"but-1\"");
  const harness::Result result = harness::compile(
      "x.storyboard",
      harness::change(
          text, "</splitView>",
          "</splitView></subviews><constraints>"
          "<constraint firstItem=\"but-1\" firstAttribute=\"leading\" "
          "secondItem=\"cv-1\" secondAttribute=\"leading\" constant=\"20\" "
          "id=\"lea-1\"/>"
          "<constraint firstAttribute=\"trailing\" secondItem=\"but-1\" "
          "secondAttribute=\"trailing\" constant=\"20\" id=\"tra-1\"/>"
          "</constraints><subviews>"),
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "tie the width of");
}

// Measured with macOS 26: a 0 that is left out comes back as a negative
// minimum in a storyboard.
TEST("a negative minimum of a progress indicator is its value") {
  const std::string document = harness::change(
      harness::readData("windows/additions.storyboard"), "id=\"pr-3\"",
      "minValue=\"-10\" id=\"pr-3\"");
  std::string text;
  CHECK_EQ(harness::compile("x.storyboard", document,
                            {"--target-device", "mac",
                             "--minimum-deployment-target", "14.0"})
               .status,
           0);
  REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", text,
                                     /*reference=*/false));
  CHECK_CONTAINS(text, "NSProgressIndicatorDoubleValue double -10");
}

TEST("a first item that is the view is the same as none") {
  const std::string text =
      harness::readData("windows/view-classes.storyboard");
  const std::string width = "firstAttribute=\"width\" constant=\"300\"";
  const std::vector<std::string> options = {
      "--target-device", "mac", "--minimum-deployment-target", "14.0"};
  std::string implicit, explicitly;
  CHECK_EQ(harness::compile("x.storyboard", text, options).status, 0);
  REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", implicit,
                                     /*reference=*/false));
  CHECK_EQ(harness::compile("x.storyboard",
                            harness::change(text, width,
                                            "firstItem=\"cv-2\" " + width),
                            options)
               .status,
           0);
  REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", explicitly,
                                     /*reference=*/false));
  CHECK_EQ(explicitly, implicit);
}

TEST("a separator with a submenu in a pop-up button is refused") {
  checkRefused("windows/view-classes.storyboard",
               "<menuItem title=\"One\" state=\"on\" id=\"itm-1\"/>",
               "<menuItem title=\"One\" state=\"on\" id=\"itm-1\"/>"
               "<menuItem isSeparatorItem=\"YES\" id=\"sep-1\">"
               "<menu key=\"submenu\" title=\"S\" id=\"sub-1\"/></menuItem>",
               "that is a separator with a submenu");
}

TEST("window controllers that are not supported") {
  checkRefused(Template,
               "<segue destination=\"vc-1\" kind=\"relationship\" "
               "relationship=\"window.shadowedContentViewController\" "
               "id=\"seg-1\"/>",
               "", "without a window and a content view controller");
  checkRefused(Template, "initialViewController=\"wc-1\"", "",
               "that nothing can reach");
  checkRefused(Template, "kind=\"relationship\"", "kind=\"modal\"", "\"kind\"");
}

TEST("a second outlet of a window controller's window is refused") {
  checkRefused("windows/controller-bindings.storyboard",
               "<outlet property=\"window\"",
               "<outlet property=\"window\" destination=\"win-1\" "
               "id=\"own-2\"/><outlet property=\"window\"",
               "a second outlet \"window\"");
}
