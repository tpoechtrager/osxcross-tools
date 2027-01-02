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

// Symbols of the system in XIBs of iOS. Apple's ibtool writes two NIBs for one
// below iOS 14.0, so the document is not among those of documents.h.

#include <string>

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

harness::Result compileAt(const std::string &document, const char *target) {
  return harness::compile("x.xib", document,
                          {"--module", "App", "--target-device", "iphone",
                           "--minimum-deployment-target", target});
}

std::string makeImageView() {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"24128\" "
         "targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\">"
         IOS_DEPENDENCIES
         "<objects><placeholder placeholderIdentifier=\"IBFilesOwner\" "
         "id=\"-1\"/><placeholder "
         "placeholderIdentifier=\"IBFirstResponder\" id=\"-2\"/>"
         "<imageView id=\"v\" image=\"a\"><rect key=\"frame\" "
         "x=\"0\" y=\"0\" width=\"10\" height=\"10\"/></imageView>"
         "</objects></document>";
}

} // unnamed namespace

// 14.0 is the first target without a second NIB.
TEST("symbols in image views and buttons give Apple's output") {
  for (const std::string name :
       {"symbol-images", "symbol-configurations", "symbol-values"})
    for (const std::string target : {"14.0", "17.0"}) {
      CHECK_EQ(compileAt(harness::readData("ios/" + name + ".xib"),
                         target.c_str())
                   .status,
               0);
      std::string text;
      REQUIRE(harness::writeProductsText(ut::tmpDir() + "/out", text,
                                         /*reference=*/false));
      CHECK_EQ(text,
               harness::readData("ios/" + name + "-xib@" + target + ".txt"));
    }
}

TEST("an image without a catalog beside a symbol resource of its name") {
  const std::string document = harness::change(
      makeImageView(), "</objects>",
      "</objects><resources><image name=\"a\" catalog=\"system\" "
      "width=\"1\" height=\"1\"/></resources>");
  CHECK_EQ(compileAt(document, "17.0").status, 0);
}

TEST("what was not measured about symbols") {
  const std::string document = harness::readData("ios/symbol-images.xib");
  const auto check = [](const std::string &changed, const char *message,
                        const char *target) {
    const harness::Result result = compileAt(changed, target);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check(document, "\"catalog\"", "13.0");
  check(harness::change(document, "catalog=\"system\">", "catalog=\"x\">"),
        "\"catalog\"", "17.0");
  check(harness::change(document, "scale=\"small\"", "scale=\"huge\""),
        "\"scale\"", "17.0");
  check(harness::change(document, "scale=\"small\"",
                        "configurationType=\"x\""),
        "\"configurationType\"", "17.0");
  // A point size or a weight belong to the type "pointSize".
  for (const char *attribute : {"pointSize", "weight"})
    check(harness::change(document, "scale=\"small\"",
                          std::string(attribute) + "=\"9\""),
          ("\"" + std::string(attribute) + "\"").c_str(), "17.0");
  check(harness::change(document, "configurationType=\"font\"",
                        "configurationType=\"font\" weight=\"bold\""),
        "\"weight\"", "17.0");
  check(harness::change(document, "scale=\"small\"",
                        "configurationType=\"pointSize\" pointSize=\"0\""),
        "\"pointSize\"", "17.0");
  check(harness::change(document, "scale=\"small\"",
                        "configurationType=\"pointSize\" weight=\"x\""),
        "\"weight\"", "17.0");
  check(harness::change(document, "symbolScale=\"medium\"",
                        "variableValue=\"2\""),
        "\"variableValue\"", "17.0");
  // Apple writes 0 or -0 for the image that 0 and -0 share.
  check(harness::change(document, "symbolScale=\"medium\"",
                        "variableValue=\"-0\""),
        "\"variableValue\"", "17.0");
  check(harness::change(document, "UICTFontTextStyleFootnote", "x"),
        "\"style\"", "17.0");
  check(harness::change(document, "renderingMode=\"original\"",
                        "renderingMode=\"x\""),
        "\"renderingMode\"", "17.0");
}
