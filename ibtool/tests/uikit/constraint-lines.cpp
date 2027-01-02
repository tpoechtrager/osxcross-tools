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

// The order of constraints of one kind: by their lines and by the levels of
// their items.

#include <string>

#include "compare-data.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

// Lines as long from places apart, alignments that the frames do not meet,
// items of other levels, constraints of the owner with other constants and the
// safe area.
TEST("constraints of one kind have Apple's order") {
  for (const char *target : {"12.0", "13.0", "17.0"})
    compareData("ios/constraint-lines.xib", "iphone", target);
}

namespace {

std::string makeView(const char *id, const char *frame,
                     const std::string &content = "") {
  return std::string("<view id=\"") + id + "\"><rect key=\"frame\" " + frame +
         "/>" + content + "</view>";
}

// A view 'root' with these subviews and constraints.
std::string makeTree(const std::string &subviews,
                     const std::string &constraints) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"24128\" "
         "targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "useSafeAreas=\"YES\">" IOS_DEPENDENCIES "<objects>"
         "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
         "<placeholder placeholderIdentifier=\"IBFirstResponder\" "
         "id=\"-2\"/>"
         "<view id=\"root\"><rect key=\"frame\" x=\"0\" y=\"0\" "
         "width=\"400\" height=\"400\"/><subviews>" +
         subviews + "</subviews><constraints>" + constraints +
         "</constraints></view></objects></document>\n";
}

// From A to 'item'.
std::string makeConstraint(const char *id, const char *item,
                           const std::string &attributes) {
  return std::string("<constraint id=\"") + id +
         "\" firstItem=\"A\" secondItem=\"" + item + "\" " + attributes + "/>";
}

// A view with subviews A to C at these frames, and constraints from A to the
// others.
std::string makeXib(const char *a, const char *b, const char *c,
                    const std::string &attributes) {
  return makeTree(makeView("A", a) + makeView("B", b) + makeView("C", c),
                  makeConstraint("toB", "B", attributes) +
                      makeConstraint("toC", "C", attributes));
}

void checkUnknown(const std::string &document) {
  ut::Context context(document);
  const harness::Result result = harness::compile(
      "x.xib", document,
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "two constraints of one kind");
}

const char *below =
    "firstAttribute=\"top\" secondAttribute=\"bottom\" constant=\"50\"";

} // unnamed namespace

TEST("widths that nearly agree leave the middle of a line unknown") {
  checkUnknown(makeXib("x=\"100\" y=\"100\" width=\"60\" height=\"20\"",
                       "x=\"0\" y=\"0\" width=\"59.9\" height=\"50\"",
                       "x=\"200\" y=\"0\" width=\"20\" height=\"50\"", below));
}

// Both lines span the height of A, B and C, to items in two places.
TEST("lengths that are sums of fractions are not compared for a tie") {
  checkUnknown(
      makeXib("x=\"100\" y=\"10.1\" width=\"60\" height=\"20.3\"",
              "x=\"0\" y=\"10.1\" width=\"20\" height=\"20.3\"",
              "x=\"200\" y=\"10.1\" width=\"20\" height=\"20.3\"",
              "firstAttribute=\"leading\" secondAttribute=\"leading\""));
}

// 133.82999999999998 + 140.34 / 2 is 204 here and 203 for Apple's tool.
TEST("a whole point from fractions is not rounded") {
  checkUnknown(makeXib(
      "x=\"234.2\" y=\"236.94\" width=\"26.99\" height=\"86.37\"",
      "x=\"179.13\" y=\"133.82999999999998\" width=\"31.06\" "
      "height=\"140.34\"",
      "x=\"79.3\" y=\"199.56\" width=\"103.69\" height=\"136.88\"",
      "firstAttribute=\"top\" constant=\"-32.04\" "
      "secondAttribute=\"centerY\""));
}

// The owner is the other item of both; only edges and dimensions go by the
// ids.
TEST("centers of the owner with other constants") {
  std::string document =
      makeXib("x=\"10\" y=\"10\" width=\"60\" height=\"20\"",
              "x=\"0\" y=\"0\" width=\"20\" height=\"20\"",
              "x=\"200\" y=\"0\" width=\"20\" height=\"20\"",
              "firstAttribute=\"centerX\" secondAttribute=\"centerX\"");
  const std::string constraints =
      "<constraint id=\"c1\" firstItem=\"A\" firstAttribute=\"centerX\" "
      "secondItem=\"root\" secondAttribute=\"centerX\" constant=\"5\"/>"
      "<constraint id=\"c2\" firstItem=\"A\" firstAttribute=\"centerX\" "
      "secondItem=\"root\" secondAttribute=\"centerX\"/>";
  const std::string list = "<constraints>";
  const size_t at = document.find(list) + list.size();
  const size_t end = document.find("</constraints>");
  document.replace(at, end - at, constraints);
  checkUnknown(document);
}

namespace {

const char *centerAttributes =
    "firstAttribute=\"centerX\" secondAttribute=\"centerX\"";

const std::string Tens = "width=\"10\" height=\"10\"";

} // unnamed namespace

// The two to B have one frame, which says nothing about their starts where
// the alignment without constant is not met; so is the one to C.
TEST("every two of three lines as long have to be known") {
  const std::string center = centerAttributes;
  checkUnknown(makeTree(
      makeView("A", ("x=\"10\" y=\"0\" " + Tens).c_str()) +
          makeView("B", ("x=\"0\" y=\"0\" " + Tens).c_str()) +
          makeView("C", ("x=\"20\" y=\"0\" " + Tens).c_str()),
      makeConstraint("a", "B", center) +
          makeConstraint("b", "B", center + " constant=\"10\"") +
          makeConstraint("c", "C", center + " constant=\"-10\"")));
}

// Apple's ibtool orders them by the starts, and that of the first is not
// known.
TEST("a center without constant that is not met has no start") {
  const std::string center = centerAttributes;
  checkUnknown(
      makeTree(makeView("A", ("x=\"10\" y=\"0\" " + Tens).c_str()) +
                   makeView("B", ("x=\"0\" y=\"0\" " + Tens).c_str()),
               makeConstraint("a", "B", center) +
                   makeConstraint("b", "B", center + " constant=\"10\"")));
}

// 0.17 + 0.83 is 1 here and can be less for Apple's tool.
TEST("a whole point that is a sum of fractions is not rounded") {
  const std::string inner =
      "<subviews>" + makeView("B", ("x=\"0.83\" y=\"0\" " + Tens).c_str()) +
      "</subviews>";
  checkUnknown(makeTree(
      makeView("A", ("x=\"100\" y=\"200\" " + Tens).c_str()) +
          makeView("P", "x=\"0.17\" y=\"0\" width=\"50\" height=\"50\"",
                   inner) +
          makeView("Q", "x=\"0\" y=\"100\" width=\"50\" height=\"50\"",
                   "<subviews>" +
                       makeView("C", ("x=\"1\" y=\"0\" " + Tens).c_str()) +
                       "</subviews>"),
      makeConstraint("a", "B",
                     "firstAttribute=\"leading\" constant=\"99\" "
                     "secondAttribute=\"leading\"") +
          makeConstraint("b", "C",
                         "firstAttribute=\"leading\" constant=\"99\" "
                         "secondAttribute=\"leading\"")));
}

TEST("a center missed by a little is not met") {
  const std::string center = centerAttributes;
  checkUnknown(
      makeXib(("x=\"10.25\" y=\"10\" " + Tens).c_str(),
              ("x=\"10.2500005\" y=\"0\" " + Tens).c_str(),
              ("x=\"10.25\" y=\"20\" " + Tens).c_str(), center));
}

// Apple's geometry for attributes of both directions is not known.
TEST("lines as long of a left edge to a top edge") {
  checkUnknown(makeXib(
      "x=\"100\" y=\"100\" width=\"20\" height=\"20\"",
      "x=\"0\" y=\"40\" width=\"20\" height=\"20\"",
      "x=\"30\" y=\"40\" width=\"20\" height=\"40\"",
      "firstAttribute=\"left\" secondAttribute=\"top\" constant=\"5\""));
}

// One frame for both, so far out that the distance is not a number.
TEST("lines whose distance is not finite") {
  const std::string far = "x=\"1e200\" y=\"0\" " + Tens;
  checkUnknown(makeXib(("x=\"1e200\" y=\"100\" " + Tens).c_str(), far.c_str(),
                       far.c_str(), below));
}
