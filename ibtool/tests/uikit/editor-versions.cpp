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

// A XIB with these objects beside the placeholders.
std::string makeXib(const std::string &toolsVersion,
                    const std::string &objects) {
  std::string text = makeButtonXib(toolsVersion, makePlugIn("24063"), "");
  const size_t begin = text.find("<button ");
  const size_t end = text.find("</objects>");
  return text.replace(begin, end - begin, objects);
}

// A storyboard whose document has this color.
std::string makeStoryboard(const std::string &toolsVersion,
                           const std::string &color) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch."
         "Storyboard.XIB\" version=\"3.0\" toolsVersion=\"" +
         toolsVersion +
         "\" targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "colorMatched=\"YES\">" +
         makePlugIn("24063") + "<scenes/>" + color + "</document>\n";
}

harness::Result compileXib(const std::string &document) {
  const bool storyboard =
      document.find("Storyboard.XIB") != std::string::npos;
  return harness::compile(storyboard ? "x.storyboard" : "x.xib", document,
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

TEST("safe areas need a toolsVersion from 11050 on") {
  const std::string safeAreas = "useSafeAreas=\"YES\"";
  checkRefused(makeButtonXib("11001", makePlugIn("24063"), safeAreas),
               "below 11050");
  CHECK_EQ(compileXib(makeButtonXib("11050", makePlugIn("24063"), safeAreas))
               .status,
           0);
  CHECK_EQ(
      compileXib(makeButtonXib("11001", makePlugIn("24063"), "")).status, 0);
}

TEST("a document of iOS has a toolsVersion") {
  checkRefused(makeButtonXib("", makePlugIn("24063"), ""),
               "without a toolsVersion");
}

TEST("views without a frame need a current toolsVersion") {
  const char *const views[][2] = {
      {"<view id=\"c\"><subviews>", "<toolbar id=\"t\"/></subviews></view>"},
      {"<tableViewCell id=\"c\"><rect key=\"frame\" x=\"0\" y=\"0\" "
       "width=\"320\" height=\"44\"/><tableViewCellContentView "
       "key=\"contentView\" id=\"d\"/>",
       "</tableViewCell>"},
  };
  for (const auto &view : views) {
    const std::string content = std::string(view[0]) + view[1];
    checkRefused(makeXib("11001", content), "without a <rect>");
    CHECK_NOT_CONTAINS(compileXib(makeXib("11050", content)).out,
                       "without a <rect>");
  }
}

TEST("colors of storyboards need a current toolsVersion") {
  const char *const kinds[] = {
      "white=\"0.5\" alpha=\"1\" colorSpace=\"calibratedWhite\"",
      "red=\"0\" green=\"0\" blue=\"1\" alpha=\"1\" "
      "colorSpace=\"calibratedRGB\"",
      "red=\"0\" green=\"0\" blue=\"1\" alpha=\"1\" "
      "colorSpace=\"custom\" customColorSpace=\"displayP3\"",
      "name=\"a\"",
  };
  for (const char *kind : kinds) {
    const std::string color =
        std::string("<color key=\"backgroundColor\" ") + kind + "/>";
    checkRefused(makeStoryboard("11001", color), "of this kind");
    CHECK_NOT_CONTAINS(compileXib(makeStoryboard("11050", color)).out,
                       "of this kind");
  }
  for (const char *kind :
       {"systemColor=\"labelColor\"",
        "red=\"0\" green=\"0\" blue=\"1\" alpha=\"1\" "
        "colorSpace=\"custom\" customColorSpace=\"sRGB\""})
    CHECK_NOT_CONTAINS(
        compileXib(makeStoryboard("11001", std::string("<color "
                                                       "key=\"a\" ") +
                                               kind + "/>"))
            .out,
        "of this kind");
}
