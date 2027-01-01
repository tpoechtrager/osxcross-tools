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
