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

// Which constraints of macOS views have a known order, on short documents.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/test.h"

namespace {

// A window with 'views' in its content view, which has 'constraints'.
std::string makeDocument(const std::string &views,
                         const std::string &constraints) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<document type=\"com.apple.InterfaceBuilder3.Cocoa.XIB\" "
         "version=\"3.0\" toolsVersion=\"23000\" "
         "targetRuntime=\"MacOSX.Cocoa\" propertyAccessControl=\"none\" "
         "useAutolayout=\"YES\"><objects>"
         "<customObject id=\"-2\" userLabel=\"File's Owner\"/>"
         "<customObject id=\"-1\" userLabel=\"First Responder\" "
         "customClass=\"FirstResponder\"/>"
         "<customObject id=\"-3\" userLabel=\"Application\" "
         "customClass=\"NSObject\"/>"
         "<window title=\"W\" id=\"win-1\"><windowStyleMask "
         "key=\"styleMask\" titled=\"YES\"/><rect key=\"contentRect\" "
         "x=\"283\" y=\"311\" width=\"700\" height=\"500\"/>"
         "<view key=\"contentView\" id=\"vie-1\"><rect key=\"frame\" x=\"0\" "
         "y=\"0\" width=\"700\" height=\"500\"/>"
         "<autoresizingMask key=\"autoresizingMask\"/><subviews>" +
         views + "</subviews><constraints>" + constraints +
         "</constraints></view></window></objects></document>";
}

std::string makeView(const std::string &id, const std::string &x,
                     const std::string &y, const std::string &width,
                     const std::string &height) {
  return "<customView fixedFrame=\"YES\" "
         "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"" +
         id + "\"><rect key=\"frame\" x=\"" + x + "\" y=\"" + y +
         "\" width=\"" + width + "\" height=\"" + height +
         "\"/></customView>";
}

harness::Result compile(const std::string &document) {
  return harness::compile(
      "lines.xib", document,
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
}

void checkUnknown(const std::string &document) {
  const harness::Result result = compile(document);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "The order of two constraints is not known");
}

} // unnamed namespace

TEST("views whose distances differ too little have no order in either way") {
  // The squares of the distances from the top left corner are 1000000 and
  // 1000001.
  const std::string views = makeView("v-1", "1000", "470", "80", "30") +
                            makeView("v-2", "1000", "469", "80", "30");
  const std::string one = "<constraint firstItem=\"v-1\" "
                          "firstAttribute=\"width\" constant=\"80\" "
                          "id=\"c-1\"/>";
  const std::string two = "<constraint firstItem=\"v-2\" "
                          "firstAttribute=\"width\" constant=\"80\" "
                          "id=\"c-2\"/>";
  checkUnknown(makeDocument(views, one + two));
  checkUnknown(makeDocument(views, two + one));
}
