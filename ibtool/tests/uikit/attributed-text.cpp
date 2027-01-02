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

// The attributed text of labels and the attributed titles of buttons.

#include <string>

#include "compare-data.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// A XIB with one view of this element.
std::string makeDocument(const std::string &view) {
  std::string text = harness::readData("ios/attributed-text.xib");
  const size_t begin = text.find("<label ");
  const size_t end = text.find("</subviews>");
  REQUIRE(begin != std::string::npos);
  REQUIRE(end != std::string::npos);
  text.replace(begin, end - begin, view);
  return text;
}

std::string makeLabel(const std::string &fragments,
                      const std::string &attributes = std::string(),
                      const std::string &after = std::string()) {
  return makeDocument("<label id=\"l\" usesAttributedText=\"YES\" " +
                      attributes +
                      "><rect key=\"frame\" x=\"0\" y=\"0\" width=\"50\" "
                      "height=\"30\"/><attributedString "
                      "key=\"attributedText\">" +
                      fragments + "</attributedString>" + after + "</label>");
}

std::string makeButton(const std::string &state,
                       const std::string &attributes =
                           "hasAttributedTitle=\"YES\"",
                       const std::string &after = std::string()) {
  return makeDocument("<button id=\"b\" " + attributes +
                      "><rect key=\"frame\" x=\"0\" y=\"0\" width=\"50\" "
                      "height=\"30\"/>" +
                      state + after + "</button>");
}

const char *const Font =
    "<font key=\"NSFont\" metaFont=\"system\" size=\"15\"/>";

std::string makeFragment(const std::string &attributes) {
  return "<fragment content=\"a\"><attributes>" + attributes +
         "</attributes></fragment>";
}

std::string makeParagraph(const std::string &attributes) {
  return "<paragraphStyle key=\"NSParagraphStyle\" " + attributes + "/>";
}

std::string makeState(const std::string &fragments,
                      const std::string &attributes = std::string()) {
  return "<state key=\"normal\" " + attributes +
         "><attributedString key=\"attributedTitle\">" + fragments +
         "</attributedString></state>";
}

void checkRefused(const std::string &document, const char *message) {
  const harness::Result result =
      harness::compile("x.xib", document,
                       {"--target-device", "iphone",
                        "--minimum-deployment-target", "17.0"});
  ut::Context context(message);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

// The fixture of all attributes is in TestDocuments; this one has what changes
// nothing.
TEST("what changes nothing beside an attributed string") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    compareData("ios/attributed-text-ignored.xib", "iphone", target);
}

TEST("what was not measured about attributed text of labels") {
  checkRefused(makeLabel(makeFragment("")), "without a font");
  checkRefused(makeLabel(makeFragment(
                   "<font key=\"NSFont\" size=\"15\" name=\"Georgia\"/>")),
               "not a font");
  checkRefused(makeLabel(makeFragment(
                   "<font key=\"NSFont\" metaFont=\"system\"/>")),
               "size");
  const std::string font = Font;
  for (const char *attribute :
       {"headIndent", "paragraphSpacing", "lineSpacing", "minimumLineHeight",
        "hyphenationFactor"})
    checkRefused(makeLabel(makeFragment(
                     font + makeParagraph(std::string(attribute) + "=\"1\""))),
                 attribute);
  checkRefused(makeLabel(makeFragment(
                   font +
                   makeParagraph("baseWritingDirection=\"leftToRight\""))),
               "baseWritingDirection");
  checkRefused(makeLabel(makeFragment(font + "<integer key=\"NSStrikethrough\" "
                                             "value=\"1\"/>")),
               "integer");
  checkRefused(makeLabel(makeFragment(
                   font + "<color key=\"NSColor\" name=\"labelColor\" "
                          "catalog=\"System\" colorSpace=\"catalog\"/>")),
               "name");
  // Paragraph styles that differ after text without one.
  checkRefused(
      makeLabel(makeFragment(font) +
                makeFragment(font + makeParagraph("alignment=\"left\"")) +
                makeFragment(font + makeParagraph("alignment=\"right\""))),
      "paragraph styles");
  checkRefused(makeLabel(makeFragment(font), "",
                         "<size key=\"shadowOffset\" width=\"1\" "
                         "height=\"1\"/>"),
               "shadow offset");
  checkRefused(makeLabel(makeFragment(font), "enabled=\"NO\""), "enabled");
}

TEST("what was not measured about attributed titles") {
  const std::string font = Font;
  const std::string state = makeState(makeFragment(font));
  checkRefused(makeButton(state, ""), "hasAttributedTitle");
  checkRefused(makeButton("<state key=\"normal\" title=\"a\"/>"),
               "hasAttributedTitle");
  checkRefused(makeButton(makeState(makeFragment(font), "title=\"a\"")),
               "a title and an attributed title");
  checkRefused(
      makeButton(makeState(makeFragment(
          font + makeParagraph("lineBreakMode=\"truncatingTail\"")))),
      "lineBreakMode");
  checkRefused(makeButton(makeState(makeFragment(
                   font + makeParagraph("lineHeightMultiple=\"1.5\"")))),
               "lineHeightMultiple");
  checkRefused(makeButton(state, "hasAttributedTitle=\"YES\"",
                          "<buttonConfiguration key=\"configuration\" "
                          "style=\"plain\"/>"),
               "hasAttributedTitle");
}
