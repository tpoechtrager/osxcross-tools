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

// XIBs of iOS whose output is not known, and what is known about their order.

#include <string>
#include <vector>

#include "harness/nib-query.h"
#include "test-framework/test.h"

namespace {

const char *const Proxies =
    "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
    "<placeholder placeholderIdentifier=\"IBFirstResponder\" id=\"-2\"/>";

std::string makeXib(const std::string &objects) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "useTraitCollections=\"YES\" "
         "useSafeAreas=\"YES\" colorMatched=\"YES\">\n"
         "<objects>" +
         objects + "</objects>\n</document>\n";
}

std::string makeRect(const std::string &x, const std::string &y,
                     const std::string &width, const std::string &height) {
  return "<rect key=\"frame\" x=\"" + x + "\" y=\"" + y + "\" width=\"" +
         width + "\" height=\"" + height + "\"/>";
}

std::string makeView(const std::string &id, const std::string &x,
                     const std::string &y, const std::string &content = "") {
  return "<view id=\"" + id + "\">" + makeRect(x, y, "10", "10") + content +
         "</view>";
}

// The XIB of one view with these subviews and constraints.
std::string makeTree(const std::string &subviews,
                     const std::string &constraints) {
  return makeXib(Proxies + std::string("<view id=\"root\">") +
                 makeRect("0", "0", "100", "100") + "<subviews>" + subviews +
                 "</subviews><constraints>" + constraints +
                 "</constraints></view>");
}

std::string makeConstraint(const std::string &id,
                           const std::string &attributes) {
  return "<constraint id=\"" + id + "\" " + attributes + "/>";
}

harness::Result compileXib(const std::string &document,
                           const std::string &target = "17.0") {
  return harness::compile("x.xib", document,
                          {"--target-device", "iphone",
                           "--minimum-deployment-target", target});
}

void checkRefused(const std::string &document, const char *message,
                  const std::string &target = "17.0") {
  ut::Context context(document);
  const harness::Result result = compileXib(document, target);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
  CHECK(result.out.find("Internal error") == std::string::npos);
}

std::string makeTop(const std::string &id, const std::string &item) {
  return makeConstraint(id, "firstItem=\"" + item +
                                "\" firstAttribute=\"top\" secondItem=\"root\" "
                                "secondAttribute=\"top\"");
}

} // unnamed namespace

TEST("groups of constraints whose places go round in circles") {
  // A before B as seen from A, B before C and C before A as seen from the root.
  const std::string subviews =
      makeView("A", "10", "0",
               "<subviews>" + makeView("B", "-8", "0") + "</subviews>") +
      makeView("C", "5", "0");
  checkRefused(makeTree(subviews, makeTop("a", "A") + makeTop("b", "B") +
                                      makeTop("c", "C")),
               "order of the constraints of these places");
}

TEST("places whose distance is not a number") {
  checkRefused(makeTree(makeView("A", "1e200", "3e200") +
                            makeView("B", "2e200", "0"),
                        makeTop("a", "A") + makeTop("b", "B")),
               "order of the constraints of these places");
}

TEST("constraints that differ only in constant or multiplier") {
  const std::string width = "firstAttribute=\"width\" priority=\"750\" ";
  checkRefused(makeTree("",
                        makeConstraint("a", width + "constant=\"20\"") +
                            makeConstraint("b", width + "constant=\"10\"")),
               "two constraints of one kind");
  const std::string aspect = "firstAttribute=\"width\" firstItem=\"root\" "
                             "secondItem=\"root\" secondAttribute=\"height\" ";
  checkRefused(makeTree("",
                        makeConstraint("a", aspect + "multiplier=\"2\"") +
                            makeConstraint("b", aspect + "multiplier=\"3\"")),
               "two constraints of one kind");
}

TEST("attributes that do not go together") {
  for (const char *attributes :
       {"firstAttribute=\"top\" constant=\"10\"",
        "firstAttribute=\"width\" secondItem=\"root\" secondAttribute=\"top\"",
        "firstAttribute=\"top\" firstItem=\"v\" secondItem=\"root\" "
        "secondAttribute=\"height\"",
        "firstAttribute=\"width\" symbolic=\"YES\"",
        "firstAttribute=\"width\" firstItem=\"v\" secondItem=\"root\" "
        "secondAttribute=\"width\" symbolic=\"YES\""})
    checkRefused(makeTree(makeView("v", "0", "0"),
                          makeConstraint("c", attributes)),
                 "not of a supported kind");
}

// A safe area and an image at the same place: the ids decide, as measured for
// launch screens too.
TEST("a safe area and a view at one place are ordered by their ids") {
  const std::string constraints =
      makeConstraint("c1", "firstItem=\"z\" firstAttribute=\"centerX\" "
                           "secondItem=\"a\" secondAttribute=\"centerX\"") +
      makeConstraint("c2", "firstItem=\"a\" firstAttribute=\"centerY\" "
                           "secondItem=\"root\" secondAttribute=\"centerY\"");
  const std::string document = makeXib(
      Proxies + std::string("<view id=\"root\">") +
      makeRect("0", "0", "100", "100") + "<subviews>" + makeView("a", "0", "0") +
      "</subviews><viewLayoutGuide key=\"safeArea\" id=\"z\"/><constraints>" +
      constraints + "</constraints></view>");
  REQUIRE(compileXib(document).status == 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  std::vector<std::string> order;
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (harness::get(archive, i, "NSShouldBeArchived") == "true")
      order.push_back(harness::get(archive, i, "NSFirstAttribute"));
  CHECK_EQ(order.size(), 2u);
  if (order.size() == 2) {
    CHECK_EQ(order[0], "10"); // centerY
    CHECK_EQ(order[1], "9");
  }
}

TEST("sizes of labels that a float does not take") {
  for (const char *attributes :
       {"preferredMaxLayoutWidth=\"1e100\"",
        "adjustsFontSizeToFit=\"YES\" "
        "minimumScaleFactor=\"1e100\"",
        "adjustsFontSizeToFit=\"YES\" minimumFontSize=\"1e100\""})
    checkRefused(makeXib(Proxies + std::string("<label id=\"l\" ") +
                         attributes + ">" + makeRect("0", "0", "10", "10") +
                         "</label>"),
                 "is not supported");
  // The factor that comes out of a small font.
  checkRefused(makeXib(Proxies + std::string("<label id=\"l\" "
                                             "adjustsFontSizeToFit=\"YES\" "
                                             "minimumFontSize=\"10\">") +
                       makeRect("0", "0", "10", "10") +
                       "<fontDescription key=\"fontDescription\" "
                       "type=\"system\" pointSize=\"1e-100\"/></label>"),
               "\"minimumFontSize\"");
}

TEST("a XIB has one File's Owner and one First Responder") {
  const std::string owner =
      "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"a\"/>";
  const std::string responder =
      "<placeholder placeholderIdentifier=\"IBFirstResponder\" id=\"b\"/>";
  const std::string second =
      "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"c\"/>";
  for (const std::string &objects :
       {std::string(), owner, responder, owner + responder + second})
    checkRefused(makeXib(objects), "one File's Owner and one First Responder");
  CHECK_EQ(compileXib(makeXib(responder + owner)).status, 0);
}

// Equal outlets are ordered by the classes of the source and the destination,
// then by their places, not by ids or custom classes.
TEST("equal connections follow the classes of their ends") {
  const auto makeSource = [](const std::string &element, const std::string &id,
                             const std::string &attributes) {
    return "<" + element + " id=\"" + id + "\"" + attributes + ">" +
           makeRect("0", "0", "10", "10") +
           "<connections><outlet property=\"delegate\" destination=\"-1\" "
           "id=\"o" +
           id + "\"/></connections></" + element + ">";
  };
  const harness::Result result = compileXib(makeXib(
      Proxies + makeSource("view", "a", " customClass=\"A\"") +
      makeSource("label", "b", "") + makeSource("imageView", "c", "")));
  REQUIRE(result.status == 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  std::vector<std::string> sources;
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (harness::get(archive, i, "UILabel") == "delegate")
      sources.push_back(harness::get(archive, i, "UISource"));
  CHECK(sources == std::vector<std::string>(
                       {"UIImageView", "UILabel", "UIClassSwapper"}));
}
