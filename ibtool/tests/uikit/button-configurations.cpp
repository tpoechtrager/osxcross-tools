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

// Buttons with a configuration, from iOS 15.0 on.

#include <string>

#include "compare-data.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// A XIB with one button that has this configuration.
std::string makeButton(const std::string &attributes,
                       const std::string &content,
                       const std::string &after = std::string()) {
  std::string text = harness::readData("ios/button-configurations.xib");
  const size_t begin = text.find("<button ");
  const size_t end = text.find("</subviews>");
  REQUIRE(begin != std::string::npos);
  REQUIRE(end != std::string::npos);
  text.replace(begin, end - begin,
               "<button id=\"b\"><rect key=\"frame\" x=\"0\" y=\"0\" "
               "width=\"50\" height=\"30\"/><buttonConfiguration "
               "key=\"configuration\" " +
                   attributes + ">" + content + "</buttonConfiguration>" +
                   after + "</button>");
  return text;
}

void checkRefused(const std::string &document, const char *message,
                  const char *target = "17.0") {
  const harness::Result result =
      harness::compile("x.xib", document,
                       {"--target-device", "iphone",
                        "--minimum-deployment-target", target});
  ut::Context context(message);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

// The fixture of all attributes is in TestDocuments; this one has what changes
// nothing beside a configuration.
TEST("the states and the font of a configured button change nothing") {
  for (const char *target : {"15.0", "17.0", "26.0"})
    compareData("ios/button-configuration-states.xib", "iphone", target);
}

TEST("what was not measured about button configurations") {
  const std::string plain = "style=\"plain\"";
  checkRefused(makeButton(plain, ""), "from iOS 15.0 on", "14.0");
  checkRefused(makeButton("", ""), "without a style");
  checkRefused(makeButton("style=\"borderless\"", ""), "style");
  checkRefused(makeButton(plain + " showsActivityIndicator=\"NO\"", ""),
               "showsActivityIndicator");
  checkRefused(
      makeButton(plain, "<directionalEdgeInsets key=\"contentInsets\" "
                        "top=\"1\" leading=\"1\" bottom=\"1\" "
                        "trailing=\"1\"/>"),
      "directionalEdgeInsets");
  for (const char *content :
       {"<color key=\"backgroundColor\" white=\"0.5\" alpha=\"1\" "
        "colorSpace=\"custom\" "
        "customColorSpace=\"genericGamma22GrayColorSpace\"/>",
        "<color key=\"strokeColor\" systemColor=\"labelColor\"/>"})
    checkRefused(makeButton(plain, "<backgroundConfiguration "
                                   "key=\"background\">" +
                                       std::string(content) +
                                       "</backgroundConfiguration>"),
                 "color");
  checkRefused(makeButton(plain, "<backgroundConfiguration "
                                 "key=\"background\" cornerRadius=\"9\"/>"),
               "cornerRadius");
  checkRefused(
      makeButton(plain, "<color key=\"baseBackgroundColor\" white=\"1\" "
                        "alpha=\"1\" colorSpace=\"custom\" "
                        "customColorSpace=\"genericGamma22GrayColorSpace\"/>"),
      "as the background of a button");
  checkRefused(makeButton(plain, "",
                          "<color key=\"tintColor\" name=\"a\"/>"),
               "tint");
  checkRefused(
      makeButton(plain, "<preferredSymbolConfiguration "
                        "key=\"preferredSymbolConfigurationForImage\" "
                        "scale=\"large\"/>"),
      "symbol configuration");
}
