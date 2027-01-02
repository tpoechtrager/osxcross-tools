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

// The versions of the editor that a document of iOS has to name.

#include <string>

#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// A XIB with a system button, with these dependencies and this toolsVersion.
std::string makeButtonXib(const std::string &toolsVersion,
                          const std::string &dependencies,
                          const std::string &safeAreas) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"" +
         toolsVersion +
         "\" targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" " +
         safeAreas + ">" + dependencies +
         "<objects>"
         "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
         "<placeholder placeholderIdentifier=\"IBFirstResponder\" "
         "id=\"-2\"/><button buttonType=\"system\" id=\"b\">"
         "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"50\" height=\"30\"/>"
         "<state key=\"normal\" title=\"a\"/></button></objects>"
         "</document>\n";
}

std::string makePlugIn(const std::string &version) {
  return "<dependencies><plugIn identifier="
         "\"com.apple.InterfaceBuilder.IBCocoaTouchPlugin\" version=\"" +
         version + "\"/></dependencies>";
}

harness::Result compileXib(const std::string &document) {
  return harness::compile("x.xib", document,
                          {"--target-device", "iphone",
                           "--minimum-deployment-target", "17.0"});
}

void checkRefused(const std::string &document, const char *message) {
  const harness::Result result = compileXib(document);
  ut::Context context(document);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

TEST("a document of iOS names a plugIn of a current editor") {
  const char *const message = "version 6000 or later";
  checkRefused(makeButtonXib("24128", "", ""), message);
  checkRefused(makeButtonXib("24128", "<dependencies/>", ""), message);
  checkRefused(makeButtonXib("24128", makePlugIn("3600"), ""), message);
  checkRefused(makeButtonXib("24128", makePlugIn("5999"), ""), message);
  CHECK_EQ(compileXib(makeButtonXib("24128", makePlugIn("6000"), "")).status,
           0);
}

TEST("safe areas need a toolsVersion from 11200 on") {
  const std::string safeAreas = "useSafeAreas=\"YES\"";
  checkRefused(makeButtonXib("11000", makePlugIn("24063"), safeAreas),
               "below 11200");
  CHECK_EQ(compileXib(makeButtonXib("11200", makePlugIn("24063"), safeAreas))
               .status,
           0);
  CHECK_EQ(
      compileXib(makeButtonXib("11000", makePlugIn("24063"), "")).status, 0);
}
