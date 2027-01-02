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

#include <chrono>
#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "uikit/elements.h"

namespace {

const resources::NibArchive::Value *
findValue(const resources::NibArchive &archive, size_t object,
          const std::string &key) {
  for (const resources::NibArchive::Value &value :
       archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return &value;
  return nullptr;
}

const char *const Proxies =
    "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
    "<placeholder placeholderIdentifier=\"IBFirstResponder\" id=\"-2\"/>";

std::string makeXib(const std::string &objects) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"24128\" "
         "targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "useTraitCollections=\"YES\" "
         "useSafeAreas=\"YES\" colorMatched=\"YES\">\n"
         IOS_DEPENDENCIES "<objects>" +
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

TEST("centers that the frames do not meet, with lines as long") {
  // A spans 10 to 20; both lines from A to B and to C are 30 long.
  const std::string subviews = makeView("A", "0", "10") +
                               makeView("B", "20", "30") +
                               makeView("C", "50", "30");
  const std::string center = "firstItem=\"A\" firstAttribute=\"centerX\" "
                             "secondAttribute=\"centerX\" ";
  const std::string constraints =
      makeConstraint("a", center + "secondItem=\"B\"") +
      makeConstraint("b", center + "secondItem=\"C\"");
  checkRefused(makeTree(subviews, constraints), "two constraints of one kind");
}

TEST("constraints whose lines end at a margin or a baseline") {
  const std::string subviews = makeView("A", "0", "0") +
                               makeView("B", "20", "30") +
                               makeView("C", "50", "60");
  for (const char *attribute : {"leftMargin", "firstBaseline"}) {
    const std::string line = std::string("firstItem=\"A\" constant=\"5\" "
                                         "firstAttribute=\"") +
                             attribute + "\" secondAttribute=\"" + attribute +
                             "\" ";
    checkRefused(
        makeTree(subviews, makeConstraint("a", line + "secondItem=\"B\"") +
                               makeConstraint("b", line + "secondItem=\"C\"")),
        "two constraints of one kind");
  }
}

TEST("constraints whose anchors are next to a whole point") {
  // The right edge of A in P is at 0.7 + 0.2 + 0.1, just below 1.
  const std::string subviews =
      makeView("P", "0.7", "0",
               "<subviews><view id=\"A\">" + makeRect("0.2", "0", "0.1", "10") +
                   "</view></subviews>") +
      makeView("B", "20", "30") + makeView("C", "50", "60");
  const std::string right = "firstItem=\"A\" firstAttribute=\"right\" "
                            "secondAttribute=\"left\" ";
  const std::string constraints =
      makeConstraint("a", right + "secondItem=\"B\"") +
      makeConstraint("b", right + "secondItem=\"C\"");
  checkRefused(makeTree(subviews, constraints), "two constraints of one kind");
}

TEST("symbolic constraints with other numbers go by the ids") {
  // Apple's ibtool writes them by the ids, whatever their numbers (measured).
  const std::string subviews =
      makeView("A", "0", "0") + makeView("B", "20", "30");
  const std::string line = "firstItem=\"A\" firstAttribute=\"leading\" "
                           "secondItem=\"B\" secondAttribute=\"trailing\" "
                           "symbolic=\"YES\" constant=";
  const char *const numbers[][2] = {{"8", "8"}, {"8", "20"}, {"20", "8"}};
  util::Bytes expected;
  for (const auto &pair : numbers) {
    const std::string document = makeTree(
        subviews, makeConstraint("a", line + "\"" + pair[0] + "\"") +
                      makeConstraint("b", line + "\"" + pair[1] + "\""));
    ut::Context context(document);
    REQUIRE(compileXib(document).status == 0);
    util::Bytes nib;
    REQUIRE(util::readFile(ut::tmpDir() + "/out/menu.nib", nib));
    if (expected.empty())
      expected = nib;
    CHECK(nib == expected);
  }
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
      makeRect("0", "0", "100", "100") + "<subviews>" +
      makeView("a", "0", "0") +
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

// Every view takes these, or says that it does not.
TEST("common attributes of views are no internal error on any view") {
  const char *const attributes[] = {
      "opaque=\"NO\"",
      "clipsSubviews=\"YES\"",
      "userInteractionEnabled=\"NO\"",
      "multipleTouchEnabled=\"YES\"",
      "autoresizesSubviews=\"YES\"",
      "hidden=\"YES\"",
      "clearsContextBeforeDrawing=\"NO\"",
      "alpha=\"0.5\"",
      "tag=\"3\"",
      "contentMode=\"center\"",
      "semanticContentAttribute=\"forceLeftToRight\"",
      "preservesSuperviewLayoutMargins=\"YES\"",
      "layoutMarginsFollowReadableWidth=\"YES\"",
      "insetsLayoutMarginsFromSafeArea=\"NO\"",
      "horizontalHuggingPriority=\"260\"",
      "verticalHuggingPriority=\"260\"",
      "horizontalCompressionResistancePriority=\"760\"",
      "verticalCompressionResistancePriority=\"760\"",
      "restorationIdentifier=\"r\"",
      "translatesAutoresizingMaskIntoConstraints=\"NO\"",
      "fixedFrame=\"YES\""};
  const char *const color = "<color key=\"%\" white=\"0.5\" alpha=\"1\" "
                            "colorSpace=\"custom\" customColorSpace="
                            "\"genericGamma22GrayColorSpace\"/>";
  std::vector<std::string> children = {
      "<edgeInsets key=\"layoutMargins\" top=\"1\" left=\"2\" "
      "bottom=\"3\" right=\"4\"/>",
      "<directionalEdgeInsets key=\"directionalLayoutMargins\" top=\"1\" "
      "leading=\"2\" bottom=\"3\" trailing=\"4\"/>",
      "<accessibility key=\"accessibilityConfiguration\" identifier=\"x\"/>",
      "<userDefinedRuntimeAttributes><userDefinedRuntimeAttribute "
      "type=\"boolean\" keyPath=\"k\" value=\"YES\"/>"
      "</userDefinedRuntimeAttributes>"};
  for (const char *key : {"tintColor", "backgroundColor"}) {
    std::string text = color;
    text.replace(text.find('%'), 1, key);
    children.push_back(text);
  }
  size_t views = 0;
  for (size_t i = 0; i < uikit::ElementCount; ++i) {
    const nib::Element &element = uikit::Elements[i];
    // A container has no subviews, and a refresh control is of a controller.
    if (!(element.roles & nib::IsView) ||
        std::string(element.name) == "containerView" ||
        std::string(element.name) == "refreshControl")
      continue;
    ++views;
    const std::string name = element.name;
    const auto compileView = [&](const std::string &attribute,
                                 const std::string &child) {
      std::string view = "<" + name + " id=\"v\" " + attribute + ">" +
                         makeRect("0", "0", "10", "10") + child;
      // A cell has a content view.
      if (name == "tableViewCell" || name == "collectionViewCell")
        view += "<" + name + "ContentView key=\"contentView\" id=\"i\">" +
                makeRect("0", "0", "10", "10") + "</" + name + "ContentView>";
      // A visual effect view has a content view and an effect.
      if (name == "visualEffectView")
        view += "<view key=\"contentView\" id=\"i\">" +
                makeRect("0", "0", "10", "10") +
                "</view><blurEffect style=\"regular\"/>";
      // A collection view has a layout.
      if (name == "collectionView")
        view += "<collectionViewFlowLayout key=\"collectionViewLayout\" "
                "id=\"l\"/>";
      view += "</" + name + ">";
      // A content view stands in its cell, which that of a table names.
      if (!(element.roles & nib::AsObject) &&
          name.find("ContentView") != std::string::npos) {
        const std::string cell = name.substr(0, name.find("ContentView"));
        view.insert(name.size() + 1,
                    " key=\"contentView\"" +
                        std::string(cell == "tableViewCell"
                                        ? " tableViewCell=\"c\""
                                        : ""));
        view = "<" + cell + " id=\"c\">" + makeRect("0", "0", "10", "10") +
               view + "</" + cell + ">";
      }
      return compileXib(makeXib(Proxies + view));
    };
    CHECK_EQ(compileView("", "").status, 0);
    const auto check = [&](const std::string &attribute,
                           const std::string &child) {
      ut::Context context(name + " " + attribute + child);
      CHECK(compileView(attribute, child).out.find("Internal error") ==
            std::string::npos);
    };
    for (const char *attribute : attributes)
      check(attribute, "");
    for (const std::string &child : children)
      check("", child);
  }
  CHECK(views >= 4);
}

TEST("what was not measured about connections and named colors") {
  checkRefused(
      makeXib(Proxies + std::string("<view id=\"v\">") +
              makeRect("0", "0", "10", "10") +
              "<connections><outletCollection property=\"gestureRecognizers\" "
              "destination=\"t\" collectionClass=\"NSMutableArray\" "
              "appends=\"YES\" id=\"c\"/></connections></view>"
              "<tapGestureRecognizer id=\"t\"/>"),
      "\"appends\"");
  const std::string named =
      "<objects>" + std::string(Proxies) + "<view id=\"v\">" +
      makeRect("0", "0", "10", "10") +
      "<color key=\"tintColor\" name=\"Accent\"/></view></objects>\n"
      "<resources><namedColor name=\"Accent\"><color red=\"1\" "
      "green=\"0.0\" blue=\"0.0\" alpha=\"1\" colorSpace=\"custom\" "
      "customColorSpace=\"sRGB\"/></namedColor></resources>";
  std::string document = makeXib("");
  document = harness::change(document, "<objects></objects>", named);
  // A view of another size than the screen needs iOS 17.0.
  document = harness::change(document, "width=\"10\" height=\"10\"",
                             "width=\"414\" height=\"896\"");
  checkRefused(document, "named color in this place", "12.0");
  CHECK_EQ(compileXib(document, "17.0").status, 0);
}

// The components of a named color keep all their digits beside the floats.
TEST("a named color with more digits than a float has") {
  std::string document = makeXib("");
  document = harness::change(
      document, "<objects></objects>",
      "<objects>" + std::string(Proxies) + "<view id=\"v\">" +
          makeRect("0", "0", "414", "896") +
          "<color key=\"backgroundColor\" name=\"Precise\"/></view></objects>\n"
          "<resources><namedColor name=\"Precise\"><color "
          "red=\"0.90980392156862744\" green=\"0.5\" blue=\"0\" alpha=\"1\" "
          "colorSpace=\"custom\" customColorSpace=\"sRGB\"/>"
          "</namedColor></resources>");
  const harness::Result result = harness::compile(
      "x.xib", document,
      {"--module", "App", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  const resources::NibArchive::Value *background = nullptr;
  for (size_t i = 0; i < archive.objects.size() && !background; ++i)
    background = findValue(archive, i, "UIBackgroundColor");
  REQUIRE(background);
  const resources::NibArchive::Value *red =
      findValue(archive, background->integer, "UIRed-Double");
  REQUIRE(red);
  CHECK_EQ(red->number, 0.90980392156862744);
}

// Apple's ibtool takes the values of a system color from its table.
TEST("components beside the name of a system color change nothing") {
  const auto compile = [](const std::string &components) {
    const harness::Result result = harness::compile(
        "x.xib",
        makeXib(Proxies + std::string("<view id=\"v\">") +
                makeRect("0", "0", "10", "10") +
                "<color key=\"backgroundColor\" systemColor=\"linkColor\"" +
                components + "/></view>"),
        {"--module", "App", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 0);
    util::Bytes data;
    REQUIRE(util::readFile(ut::tmpDir() + "/out/menu.nib", data));
    return data;
  };
  const util::Bytes plain = compile("");
  CHECK(compile(" red=\"0.5\" green=\"0\" blue=\"1\" alpha=\"0.5\" "
                "colorSpace=\"custom\" customColorSpace=\"sRGB\"") == plain);
  CHECK(compile(" white=\"1\" colorSpace=\"calibratedRGB\"") == plain);
}

TEST("a frame of zeros and a view at the top without a size are refused") {
  checkRefused(makeXib(Proxies + std::string("<view id=\"root\">") +
                       makeRect("0", "0", "100", "100") + "<subviews>" +
                       "<stackView id=\"s\"><rect key=\"frame\"/>"
                       "</stackView></subviews></view>"),
               "without a size");
  checkRefused(makeXib(Proxies + std::string("<view id=\"v\">") +
                       makeRect("5", "5", "0", "0") + "</view>"),
               "without a size");
}

// Apple's order of the outlet collections changes from run to run, so the
// comparison takes any; ibtool keeps that of the document.
TEST("outlet collections may be in any order") {
  const auto compileCollections = [](const std::string &first,
                                     const std::string &second,
                                     const std::string &path) {
    const auto makeCollection = [](const std::string &property) {
      return "<outletCollection property=\"" + property +
             "\" destination=\"v\" collectionClass=\"NSMutableArray\" "
             "id=\"" +
             property + "\"/>";
    };
    REQUIRE(compileXib(makeXib(Proxies + std::string("<view id=\"v\">") +
                               makeRect("0", "0", "10", "10") +
                               "<connections>" + makeCollection(first) +
                               makeCollection(second) +
                               "</connections></view>"))
                .status == 0);
    util::Bytes data;
    REQUIRE(util::readFile(ut::tmpDir() + "/out/menu.nib", data));
    REQUIRE(ut::writeFile(path, std::string(data.begin(), data.end())));
  };
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  compileCollections("one", "two", a);
  compileCollections("two", "one", b);
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison);
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated["collection order"], 1u);
  harness::Comparison other;
  compileCollections("two", "three", b);
  harness::compareProducts(a, b, other);
  CHECK(!other.same());
}

TEST("what was not measured about buttons") {
  const auto check = [](const std::string &attributes,
                        const std::string &content, const char *message) {
    checkRefused(makeTree("<button id=\"b\" " + attributes + ">" +
                              makeRect("0", "0", "50", "30") + content +
                              "</button>",
                          ""),
                 message);
  };
  check("buttonType=\"detailDisclosure\"", "", "buttonType");
  check("buttonType=\"contactAdd\"", "", "buttonType");
  // Apple's ibtool drops the titles of every state.
  for (const char *type : {"close", "infoLight"})
    for (const char *state :
         {"normal", "highlighted", "disabled", "selected", "focused"})
      check("buttonType=\"" + std::string(type) + "\"",
            "<state key=\"" + std::string(state) + "\" title=\"A\"/>",
            "buttonType");
  check("buttonType=\"infoLight\" verticalHuggingPriority=\"251\"", "",
        "verticalHuggingPriority");
  check("hasAttributedTitle=\"YES\"", "", "hasAttributedTitle");
  check("role=\"destructive\"", "", "role");
  check("", "<state key=\"normal\" backgroundImage=\"x\" catalog=\"system\"/>",
        "catalog");
  check("",
        "<state key=\"normal\"><imageReference key=\"image\" image=\"x\" "
        "variableValue=\"1\"/></state>",
        "variableValue");
  check("",
        "<state key=\"normal\"><preferredSymbolConfiguration "
        "key=\"preferredSymbolConfiguration\" scale=\"large\"/></state>",
        "preferredSymbolConfiguration");
  check("", "<state key=\"application\" title=\"A\"/>", "state");
}

TEST("a close button before iOS 13.0") {
  // Below iOS 17.0 the view at the top has the size of the screen.
  const std::string document = harness::change(
      makeXib(Proxies + std::string("<view id=\"root\">") +
              makeRect("0", "0", "393", "852") +
              "<subviews><button id=\"b\" buttonType=\"close\">" +
              makeRect("0", "0", "50", "30") + "</button></subviews></view>"),
      "<objects>",
      "<device id=\"retina6_12\" orientation=\"portrait\" "
      "appearance=\"light\"/><objects>");
  checkRefused(document, "buttonType", "12.4");
  CHECK_EQ(compileXib(document, "13.0").status, 0);
}

TEST("a smallest size beside a text style that UIKit does not have") {
  for (const char *attribute : {"minimumScaleFactor", "minimumFontSize"})
    checkRefused(
        makeTree("<label id=\"l\" text=\"a\" " + std::string(attribute) +
                 "=\"1\">" + makeRect("0", "0", "50", "30") +
                 "<fontDescription key=\"fontDescription\" "
                 "style=\"UICTFontTextStyleSubheadline\"/></label>",
                 ""),
        attribute);
}

TEST("a stack view with two kinds of layout margins") {
  checkRefused(
      makeTree("<stackView id=\"s\">" + makeRect("0", "0", "50", "30") +
                   "<directionalEdgeInsets key=\"directionalLayoutMargins\" "
                   "top=\"1\" leading=\"1\" bottom=\"1\" "
                   "trailing=\"1\"/><edgeInsets key=\"layoutMargins\" "
                   "top=\"1\" left=\"1\" bottom=\"1\" right=\"1\"/>"
                   "</stackView>",
               ""),
      "two kinds of layout margins");
}

TEST("what was not measured about scroll views") {
  const auto check = [](const std::string &attributes,
                        const std::string &content, const char *message) {
    checkRefused(makeTree("<scrollView id=\"s\" " + attributes + ">" +
                              makeRect("0", "0", "50", "30") + content +
                              "</scrollView>",
                          ""),
                 message);
  };
  check("indicatorStyle=\"gray\"", "", "indicatorStyle");
  check("minimumZoomScale=\"-1\"", "", "minimumZoomScale");
  check("maximumZoomScale=\"inf\"", "", "maximumZoomScale");
  check("", "<point key=\"contentOffset\" x=\"1\" y=\"1\"/>", "point");
  check("", "<viewLayoutGuide key=\"safeArea\" id=\"g\"/>", "viewLayoutGuide");
}

TEST("what was not measured about controls") {
  const auto check = [](const char *element, const std::string &attributes,
                        const std::string &content, const char *message) {
    checkRefused(makeTree(std::string("<") + element + " id=\"c\" " +
                              attributes + ">" +
                              makeRect("0", "0", "50", "30") + content + "</" +
                              element + ">",
                          ""),
                 message);
  };
  const auto makeColor = [](const std::string &key) {
    return "<color key=\"" + key +
           "\" white=\"0.5\" alpha=\"1\" colorSpace=\"custom\" "
           "customColorSpace=\"genericGamma22GrayColorSpace\"/>";
  };
  check("activityIndicatorView", "style=\"x\"", "", "style");
  check("activityIndicatorView", "", makeColor("tintColor"), "color");
  check("activityIndicatorView", "", makeColor("color"), "color");
  check("switch", "preferredStyle=\"sliding\"", "", "preferredStyle");
  check("switch", "title=\"A\"", "", "title");
  check("progressView", "progressViewStyle=\"bar\"", "", "progressViewStyle");
  check("progressView", "progress=\"-1\"", "", "progress");
  check("slider", "value=\"inf\"", "", "value");
  check("slider", "selected=\"YES\"", "", "selected");
}

// Apple's ibtool leaves the flag out. The test document of the controls cannot
// have such an indicator: without the attribute, the output is the same.
TEST("a stopped indicator that does not hide is not written as hidden") {
  const auto make = [](const std::string &attributes) {
    return makeTree("<activityIndicatorView id=\"a\" style=\"white\" " +
                        attributes + ">" + makeRect("0", "0", "20", "20") +
                        "</activityIndicatorView>",
                    "");
  };
  const auto compileNib = [&](const std::string &attributes) {
    util::Bytes data;
    REQUIRE(compileXib(make(attributes)).status == 0);
    REQUIRE(util::readFile(ut::tmpDir() + "/out/menu.nib", data));
    return data;
  };
  CHECK(compileNib("hidden=\"YES\"") == compileNib(""));
}

// A constraint about a layout guide does not count for its scroll view.
TEST("a scroll view that only its guides constrain") {
  for (const char *key : {"frameLayoutGuide", "contentLayoutGuide"}) {
    ut::Context context(key);
    const auto compileNib = [&](const std::string &attributes) {
      const std::string scrollView =
          "<scrollView id=\"s\" " + attributes + ">" +
          makeRect("0", "0", "50", "50") + "<viewLayoutGuide key=\"" + key +
          "\" id=\"g\"/><subviews>" + makeView("v", "0", "0") +
          "</subviews><constraints>" +
          makeConstraint("c", "firstItem=\"v\" firstAttribute=\"width\" "
                              "secondItem=\"g\" secondAttribute=\"width\"") +
          "</constraints></scrollView>";
      util::Bytes data;
      REQUIRE(compileXib(makeTree(scrollView, "")).status == 0);
      REQUIRE(util::readFile(ut::tmpDir() + "/out/menu.nib", data));
      return data;
    };
    CHECK(compileNib("translatesAutoresizingMaskIntoConstraints=\"NO\"") ==
          compileNib(""));
  }
}

// The older form of a constraint counts the margin in the constant.
TEST("a constant and a margin that only fit a number each are refused") {
  const std::string xib = makeXib(
      Proxies + std::string("<view id=\"root\">") +
      makeRect("0", "0", "100", "100") +
      "<edgeInsets key=\"layoutMargins\" left=\"1e308\"/><subviews>" +
      makeView("v", "0", "0") + "</subviews><constraints>" +
      makeConstraint("c", "firstItem=\"v\" firstAttribute=\"left\" "
                          "secondItem=\"root\" secondAttribute=\"leftMargin\" "
                          "constant=\"1e308\"") +
      "</constraints></view>");
  checkRefused(xib, "constant this large");
}

// Only the colors of the table are
// known.
TEST("colors that are not measured") {
  const auto make = [](const std::string &color) {
    return makeXib(Proxies + std::string("<view id=\"v\">") +
                   makeRect("0", "0", "10", "10") +
                   "<color key=\"backgroundColor\" " + color + "/></view>");
  };
  checkRefused(make("systemColor=\"systemBlackColor\""), "\"systemColor\"");
  checkRefused(make("systemColor=\"viewFlipsideBackgroundColor\""),
               "\"systemColor\"");
  // Apple's ibtool writes no NIB with it before iOS 17.0.
  const std::string white = make("cocoaTouchSystemColor=\"whiteColor\"");
  CHECK_EQ(compileXib(white).status, 0);
  checkRefused(white, "\"cocoaTouchSystemColor\"", "16.4");
  checkRefused(make("systemColor=\"whiteColor\""), "\"systemColor\"");
  checkRefused(make("systemColor=\"labelColor\" "
                    "cocoaTouchSystemColor=\"nonsense\""),
               "\"cocoaTouchSystemColor\"");
  const std::string labelColor = make("systemColor=\"labelColor\"");
  CHECK_EQ(compileXib(labelColor).status, 0);
  // Without colorMatched, Apple's ibtool converts the other spaces in a way
  // that is not known.
  for (const char *space :
       {"sRGB", "displayP3", "genericGamma22GrayColorSpace"})
    checkRefused(
        harness::change(make("white=\"1\" red=\"1\" green=\"1\" blue=\"1\" "
                             "alpha=\"1\" colorSpace=\"custom\" "
                             "customColorSpace=\"" +
                             std::string(space) + "\""),
                        "colorMatched=\"YES\"", "colorMatched=\"NO\""),
        "only supported in calibrated gray or RGB");
  checkRefused(
      harness::change(make("red=\"1\" green=\"1\" blue=\"1\" alpha=\"1\" "
                           "colorSpace=\"deviceRGB\""),
                      "colorMatched=\"YES\"", "colorMatched=\"NO\""),
      "only supported in calibrated gray or RGB");
  // The values of the resource do not count, but have to be a color.
  const auto resource = [&](const std::string &color) {
    return harness::change(
        labelColor, "</objects>",
        "</objects><resources><systemColor name=\"labelColor\">"
        "<color " + color + "/></systemColor></resources>");
  };
  const std::string gray =
      "alpha=\"1\" colorSpace=\"custom\" "
      "customColorSpace=\"genericGamma22GrayColorSpace\"";
  CHECK_EQ(compileXib(resource("white=\"0.5\" " + gray)).status, 0);
  checkRefused(resource("white=\"abc\" " + gray), "\"white\"");
  checkRefused(resource("white=\"1e9999\" " + gray), "\"white\"");
  checkRefused(resource(gray), "\"white\"");
  checkRefused(resource("white=\"0\" alpha=\"1\" colorSpace=\"nonsense\""),
               "\"colorSpace\"");
}

TEST("what was not measured about table view cells") {
  const auto make = [](const std::string &attributes,
                       const std::string &content, const std::string &after) {
    return makeXib(Proxies + std::string("<tableViewCell id=\"c\" ") +
                   attributes + ">" + makeRect("0", "0", "100", "44") +
                   "<tableViewCellContentView key=\"contentView\" id=\"v\">" +
                   makeRect("0", "0", "100", "43") + content +
                   "</tableViewCellContentView>" + after + "</tableViewCell>");
  };
  CHECK_EQ(compileXib(make("", "", "")).status, 0);
  checkRefused(make("textLabel=\"v\"", "", ""), "\"textLabel\"");
  // Too large for the float of the NIB, and for the frame of the separator.
  checkRefused(make("indentationWidth=\"1e100\"", "", ""),
               "\"indentationWidth\"");
  checkRefused(
      harness::change(make("", "",
                           "<inset key=\"separatorInset\" minX=\"1.7e308\"/>"),
                      "width=\"100\" height=\"44\"",
                      "width=\"1.7e308\" height=\"44\""),
      "this large");
  checkRefused(make("style=\"IBUITableViewCellStyleValue3\"", "", ""),
               "\"style\"");
  // A built-in label is one directly in the content view, and one of the two.
  const std::string label = "<subviews><label id=\"l\">" +
                            makeRect("0", "0", "50", "20") +
                            "</label></subviews>";
  CHECK_EQ(compileXib(make("textLabel=\"l\"", label, "")).status, 0);
  checkRefused(make("textLabel=\"l\" detailTextLabel=\"l\"", label, ""),
               "Label\"");
  checkRefused(make("textLabel=\"l\"",
                    "<subviews><view id=\"w\">" +
                        makeRect("0", "0", "60", "30") + label +
                        "</view></subviews>",
                    ""),
               "\"textLabel\"");
  checkRefused(
      make("",
           "<accessibility key=\"accessibilityConfiguration\" label=\"x\"/>",
           ""),
      "with accessibility values");
  checkRefused(
      make("", "",
           "<viewLayoutGuide key=\"safeArea\" id=\"g\"/><constraints>" +
               makeConstraint("s", "firstItem=\"v\" firstAttribute=\"top\" "
                                   "secondItem=\"g\" secondAttribute=\"top\"") +
               "</constraints>"),
      "constraint to a guide");
  checkRefused(makeXib(Proxies + std::string("<tableViewCell id=\"c\">") +
                       makeRect("0", "0", "100", "44") + "</tableViewCell>"),
               "without a content view");
}

TEST("what was not measured about collection view cells") {
  const auto make = [](const std::string &content, const std::string &after) {
    return makeXib(Proxies + std::string("<collectionViewCell id=\"c\">") +
                   makeRect("0", "0", "100", "44") + content + after +
                   "</collectionViewCell>");
  };
  const auto view = [](const std::string &attributes,
                       const std::string &content) {
    return "<view key=\"contentView\" " + attributes + ">" +
           makeRect("0", "0", "100", "44") + content + "</view>";
  };
  const std::string identified =
      "<collectionViewCellContentView key=\"contentView\" id=\"v\">" +
      makeRect("0", "0", "100", "44") + "</collectionViewCellContentView>";
  const auto constrain = [](const std::string &item) {
    return "<constraints>" +
           makeConstraint("s", "firstItem=\"" + item +
                                   "\" firstAttribute=\"width\" "
                                   "constant=\"10\"") +
           "</constraints>";
  };
  CHECK_EQ(compileXib(make(view("", ""), "")).status, 0);
  checkRefused(make(view("id=\"v\"", ""), ""), "with an id or a custom class");
  checkRefused(make(view("customClass=\"A\"", ""), ""),
               "with an id or a custom class");
  checkRefused(make(view("", "<color key=\"backgroundColor\" white=\"1\" "
                             "alpha=\"1\" colorSpace=\"custom\" "
                             "customColorSpace="
                             "\"genericGamma22GrayColorSpace\"/>"),
                    ""),
               "<color key=\"backgroundColor\">");
  checkRefused(make(view("", constrain("c")), ""), "<constraint>");
  checkRefused(make(identified, constrain("v")), "<constraint>");
  checkRefused(make("", ""), "without a content view");
  // Apple's ibtool writes two NIBs there.
  checkRefused(make(view("", ""), constrain("c")), "iOS 12.3 to 12.x", "12.4");
}

TEST("another adaptation than full screen is refused") {
  const std::string xib = harness::change(
      makeXib(Proxies + std::string("<view id=\"v\">") +
              makeRect("0", "0", "414", "896") + "</view>"),
      "<objects>",
      "<device id=\"retina6_1\"><adaptation id=\"fullscreen\"/></device>"
      "<objects>");
  CHECK_EQ(compileXib(xib).status, 0);
  checkRefused(harness::change(xib, "\"fullscreen\"", "\"other\""),
               "another adaptation than full screen");

  const std::string storyboard =
      harness::readData("launch/safearea.storyboard");
  const auto compileStoryboard = [](const std::string &document) {
    return harness::compile("x.storyboard", document,
                            {"--target-device", "iphone",
                             "--minimum-deployment-target", "17.0"});
  };
  CHECK_EQ(compileStoryboard(storyboard).status, 0);
  const harness::Result result = compileStoryboard(
      harness::change(storyboard, "\"fullscreen\"", "\"other\""));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "another adaptation than full screen");
}

TEST("what a launch screen may not have") {
  const auto make = [](const std::string &content,
                       const std::string &objects) {
    return harness::change(
        makeXib(Proxies + std::string("<view id=\"v\">") +
                makeRect("0", "0", "414", "896") + content + "</view>" +
                objects),
        "version=\"3.0\"", "version=\"3.0\" launchScreen=\"YES\"");
  };
  CHECK_EQ(compileXib(make("", "")).status, 0);
  checkRefused(make("<userDefinedRuntimeAttributes/>", ""),
               "<userDefinedRuntimeAttributes> is not supported in a launch");
  checkRefused(make("<subviews><view id=\"s\" customClass=\"A\">" +
                        makeRect("0", "0", "10", "10") + "</view></subviews>",
                    ""),
               "custom class is not supported in a launch screen");
  checkRefused(make("", "<customObject id=\"o\" customClass=\"A\"/>"),
               "<customObject> is not supported in a launch screen");
  checkRefused(make("", "<view id=\"w\">" + makeRect("0", "0", "10", "10") +
                            "</view>"),
               "one view at the top");
  checkRefused(make("", "<panGestureRecognizer id=\"g\"/>"),
               "one view at the top");
  checkRefused(make("", "<placeholder placeholderIdentifier=\"IBExternal\" "
                        "id=\"x\"/>"),
               "placeholder of another object");

  const std::string storyboard =
      harness::readData("launch/safearea.storyboard");
  const auto compileStoryboard = [](const std::string &document) {
    return harness::compile("x.storyboard", document,
                            {"--target-device", "iphone",
                             "--minimum-deployment-target", "17.0"});
  };
  const harness::Result result = compileStoryboard(harness::change(
      storyboard, "<viewController ", "<viewController customClass=\"A\" "));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "custom class is not supported in a launch");
}

TEST("two simulated bars at one place are refused") {
  const auto make = [](const std::string &bars) {
    return makeXib(Proxies + std::string("<view id=\"v\">") +
                   makeRect("0", "0", "414", "896") + bars + "</view>");
  };
  const std::string tab =
      "<simulatedTabBarMetrics key=\"simulatedBottomBarMetrics\"/>";
  CHECK_EQ(compileXib(make(tab)).status, 0);
  checkRefused(make(tab + "<simulatedToolbarMetrics "
                          "key=\"simulatedBottomBarMetrics\"/>"),
               "two bars at one place");
  checkRefused(make("<nil key=\"simulatedBottomBarMetrics\"/>" + tab),
               "two bars at one place");
}

TEST("what was not measured about text views") {
  const auto make = [](const std::string &attributes,
                       const std::string &children,
                       const std::string &around) {
    return makeXib(Proxies + std::string("<view id=\"v\">") +
                   makeRect("0", "0", "414", "896") +
                   "<subviews><textView id=\"t\"" + attributes + ">" +
                   makeRect("0", "0", "100", "100") + children +
                   "</textView></subviews>" + around + "</view>");
  };
  CHECK_EQ(compileXib(make("", "", "")).status, 0);
  checkRefused(make("", "<subviews/>", ""), "<subviews>");
  checkRefused(make("", "<attributedString key=\"attributedText\"/>", ""),
               "<attributedString");
  checkRefused(make("", "<mutableString key=\"text\">a</mutableString>", ""),
               "<mutableString");
  checkRefused(make(" clearsOnInsertion=\"YES\"", "", ""),
               "\"clearsOnInsertion\"");
  const std::string traits = "<textInputTraits key=\"textInputTraits\" ";
  checkRefused(make("", traits + "secureTextEntry=\"YES\"/>", ""),
               "\"secureTextEntry\"");
  checkRefused(
      make("", traits + "keyboardType=\"asciiCapableNumberPad\"/>", ""),
      "\"keyboardType\"");
  std::string faces;
  for (int i = 0; i < 129; ++i)
    faces += "\xf0\x9f\x98\x80";
  checkRefused(make("", "<string key=\"text\">" + faces + "</string>", ""),
               "outside of the basic plane");
}

TEST("what was not measured about text fields") {
  const auto make = [](const std::string &attributes,
                       const std::string &children) {
    return makeXib(Proxies + std::string("<view id=\"v\">") +
                   makeRect("0", "0", "414", "896") +
                   "<subviews><textField id=\"t\"" + attributes + ">" +
                   makeRect("0", "0", "100", "30") + children +
                   "</textField></subviews></view>");
  };
  CHECK_EQ(compileXib(make("", "")).status, 0);
  checkRefused(make("", "<subviews/>"), "<subviews>");
  checkRefused(make("", "<attributedString key=\"attributedText\"/>"),
               "<attributedString");
  checkRefused(make("", "<mutableString key=\"text\">a</mutableString>"),
               "<mutableString");
  checkRefused(make(" background=\"a.png\"", ""), "\"background\"");
  for (const char *size : {"-5", "1e100"})
    checkRefused(make(" minimumFontSize=\"" + std::string(size) + "\"", ""),
                 "\"minimumFontSize\"");
  checkRefused(make(" clearsOnInsertion=\"x\"", ""),
               "\"clearsOnInsertion\"");
  checkRefused(make("", "<textInputTraits key=\"textInputTraits\" "
                        "keyboardType=\"asciiCapableNumberPad\"/>"),
               "\"keyboardType\"");
}

TEST("what was not measured about visual effect views") {
  const auto make = [](const std::string &effects, const std::string &content) {
    const std::string view = makeRect("0", "0", "100", "100");
    return makeXib(Proxies + std::string("<view id=\"v\">") +
                   makeRect("0", "0", "414", "896") +
                   "<subviews><visualEffectView id=\"e\">" + view +
                   "<view key=\"contentView\" id=\"c\">" + view + content +
                   "</view>" + effects +
                   "</visualEffectView></subviews></view>");
  };
  const std::string blur = "<blurEffect style=\"regular\"/>";
  const std::string vibrancy =
      "<vibrancyEffect>" + blur + "</vibrancyEffect>";
  CHECK_EQ(compileXib(make(blur, "")).status, 0);
  checkRefused(make("", ""), "without exactly one effect");
  checkRefused(make(blur + vibrancy, ""), "without exactly one effect");
  checkRefused(make("<vibrancyEffect/>", ""), "without a blur effect");
  checkRefused(
      make(vibrancy,
           "<color key=\"tintColor\" systemColor=\"systemRedColor\"/>"),
      "<color key=\"tintColor\">");
}

TEST("what was not measured about gesture recognizers") {
  const auto make = [](const std::string &element) {
    return makeXib(Proxies + element + "<view id=\"v\">" +
                   makeRect("0", "0", "414", "896") + "</view>");
  };
  CHECK_EQ(compileXib(make("<panGestureRecognizer id=\"g\"/>")).status, 0);
  checkRefused(make("<pinchGestureRecognizer id=\"g\" scale=\"2\"/>"),
               "\"scale\"");
  checkRefused(make("<rotationGestureRecognizer id=\"g\" "
                    "rotationInDegrees=\"30\"/>"),
               "\"rotationInDegrees\"");
  checkRefused(make("<panGestureRecognizer id=\"g\" "
                    "allowedScrollTypesMask=\"3\"/>"),
               "\"allowedScrollTypesMask\"");
  checkRefused(make("<pongPressGestureRecognizer id=\"g\" "
                    "numberOfTouchesRequired=\"0\"/>"),
               "\"numberOfTouchesRequired\"");
  checkRefused(
      makeXib(Proxies + std::string("<view id=\"v\">") +
              makeRect("0", "0", "414", "896") +
              "<gestureRecognizers><view id=\"w\"/></gestureRecognizers>"
              "</view>"),
      "<view>");
  checkRefused(make("<hoverGestureRecognizer id=\"g\"/>"),
               "<hoverGestureRecognizer>");
}

TEST("views of a controller that were not measured") {
  const std::string text = harness::readData("ios/controller.storyboard");
  const auto check = [&](const std::string &changed, const char *message) {
    ut::Context context(message);
    const harness::Result result = harness::compile(
        "x.storyboard", changed,
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  // A view with a mask, in a view of another size than the screen, would be
  // resized, also if it does not translate the mask.
  for (const char *translates :
       {"", " translatesAutoresizingMaskIntoConstraints=\"NO\""})
    check(harness::change(
              harness::change(text, "width=\"393\" height=\"852\"",
                              "width=\"375\" height=\"667\""),
              "<subviews>",
              std::string("<subviews><view id=\"msk-aa-aaa\"") + translates +
                  "><rect key=\"frame\" x=\"0\" y=\"0\" width=\"10\" "
                  "height=\"10\"/><autoresizingMask "
                  "key=\"autoresizingMask\" widthSizable=\"YES\"/></view>"),
          "that the size of the screen moves or resizes");
  check(harness::change(text, "label=\"A box\"/>",
                        "label=\"A box\"/><accessibility "
                        "key=\"accessibilityConfiguration\" label=\"b\"/>"),
        "has two <accessibility");
  check(harness::change(text, "<subviews>",
                        "<subviews><view id=\"acc-aa-aaa\" "
                        "translatesAutoresizingMaskIntoConstraints=\"NO\">"
                        "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"10\" "
                        "height=\"10\"/><accessibility "
                        "key=\"accessibilityConfiguration\" label=\"b\"/>"
                        "</view>"),
        "More than one view with accessibility");
  check(harness::change(text, "useStoryboardIdentifierAsRestorationIdentifier",
                        "restorationIdentifier=\"R\" "
                        "useStoryboardIdentifierAsRestorationIdentifier"),
        "\"restorationIdentifier\"");
  for (const char *element :
       {"<userDefinedRuntimeAttributes><userDefinedRuntimeAttribute "
        "type=\"boolean\" keyPath=\"k\" value=\"YES\"/>"
        "</userDefinedRuntimeAttributes>",
        "<accessibility key=\"accessibilityConfiguration\" label=\"c\"/>"})
    check(harness::change(text, "</viewController>",
                          std::string(element) + "</viewController>"),
          "of a view controller is not supported");
}

TEST("segues that are not supported") {
  const std::string text = harness::readData("ios/segues.storyboard");
  const auto check = [&](const std::string &from, const std::string &to,
                         const char *message) {
    ut::Context context(message);
    const harness::Result result = harness::compile(
        "x.storyboard", harness::change(text, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  for (const char *kind : {"popover", "modal", "push", "custom"})
    check("kind=\"showDetail\"", std::string("kind=\"") + kind + "\"",
          "is not supported");
  // Apple's ibtool drops these segues.
  {
    ut::Context context("a pan recognizer");
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(
            harness::change(text, "<tapGestureRecognizer ",
                            "<panGestureRecognizer "),
            "</tapGestureRecognizer>", "</panGestureRecognizer>"),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "of a <panGestureRecognizer> is not supported");
  }
  check("eventType=\"touchUpInside\" ", "",
        "beside an action of the same element");
  check("id=\"g2-aa-aaa\"/>",
        "id=\"g2-aa-aaa\"/><segue destination=\"c02-aa-aaa\" kind=\"show\" "
        "id=\"g3-aa-aaa\"/>",
        "is a second segue of one element");
  // Apple's ibtool fails with it.
  check("destination=\"c04-aa-aaa\" kind=\"show\" identifier=\"again\"",
        "destination=\"c01-aa-aaa\" kind=\"show\" identifier=\"again\"",
        "to itself");
  check("modalTransitionStyle=\"crossDissolve\"",
        "modalTransitionStyle=\"other\"", "\"other\"");
  check("identifier=\"later\"", "identifier=\"later\" animates=\"NO\"",
        "\"animates\"");
}

TEST("presentation styles that are not supported") {
  const auto check = [](const char *document, const std::string &from,
                        const std::string &to, const char *message) {
    ut::Context context(to);
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(harness::readData(document), from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check("ios/controller-styles.storyboard",
        "modalPresentationStyle=\"popover\"",
        "modalPresentationStyle=\"custom\"", "\"custom\"");
}

TEST("page and player controllers that are not supported") {
  const auto check = [](const std::string &from, const std::string &to,
                        const char *message) {
    ut::Context context(to);
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(harness::readData("ios/other-controllers.storyboard"),
                        from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  // Apple's ibtool takes the mid location without one, and fails.
  check("spineLocation=\"min\"", "", "without a spine location");
  check("spineLocation=\"min\"", "spineLocation=\"mid\"", "\"mid\"");
  check("pageSpacing=\"10\"", "pageSpacing=\"2.5\"", "\"2.5\"");
  check("pageSpacing=\"10\"", "doubleSided=\"YES\"", "doubleSided");
  check("showsPlaybackControls=\"NO\"", "requiresLinearPlayback=\"YES\"",
        "requiresLinearPlayback");
}

TEST("split view controllers and toolbars that are not supported") {
  const auto check = [](const char *document, const std::string &from,
                        const std::string &to, const char *message) {
    ut::Context context(to);
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(harness::readData(document), from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check("ios/split-controller.storyboard",
        "<segue destination=\"c03-aa-aaa\" kind=\"relationship\" "
        "relationship=\"masterViewController\" id=\"sp1\"/>",
        "", "without one master and one detail controller");
  check("ios/split-controller.storyboard", "masterViewController",
        "detailViewController", "without one master and one detail");
  // Measured only with opaque and translucent bars of each kind alone.
  check("ios/toolbars.storyboard", "translucent=\"NO\"",
        "translucent=\"NO\" opaque=\"NO\"", "\"opaque\"");
  check("ios/toolbars.storyboard", "</toolbar>", "<items/></toolbar>",
        "<items>");
}

TEST("a container with subviews") {
  checkRefused(
      makeXib(Proxies + std::string("<containerView id=\"c\">") +
              makeRect("0", "0", "10", "10") + "<subviews><view id=\"v\">" +
              makeRect("0", "0", "5", "5") +
              "</view></subviews></containerView>"),
      "<view> is not supported here");
}

TEST("containers, unwind segues and references that are not supported") {
  const std::string text = harness::readData("ios/containers.storyboard");
  const auto check = [&](const std::string &from, const std::string &to,
                         const char *message) {
    ut::Context context(message);
    const harness::Result result = harness::compile(
        "x.storyboard", harness::change(text, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  // The size of an embedded view changes from run to run with these.
  {
    ut::Context context("two containers of other sizes");
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(
            harness::change(text, "destination=\"c02-aa-aaa\" kind=\"embed\"",
                            "destination=\"c03-aa-aaa\" kind=\"embed\""),
            "id=\"c02-aa-aaa\"",
            "id=\"c02-aa-aaa\" storyboardIdentifier=\"two\""),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "in containers of several sizes");
  }
  check("destination=\"c04-aa-aaa\" kind=\"show\"",
        "destination=\"c03-aa-aaa\" kind=\"show\"",
        "the destination of another segue");
  check("destination=\"c03-aa-aaa\" kind=\"embed\"",
        "destination=\"c01-aa-aaa\" kind=\"embed\"", "into itself");
  check("kind=\"presentation\"", "kind=\"embed\"", "of a <button>");
  check("kind=\"embed\"  id=\"e3-aa-aaa\"",
        "kind=\"show\"  id=\"e3-aa-aaa\"",
        "of a <containerView>");
  check("id=\"e3-aa-aaa\"/>",
        "id=\"e3-aa-aaa\"/><segue destination=\"c06-aa-aaa\" kind=\"embed\" "
        "id=\"e4-aa-aaa\"/>",
        "is a second segue of one element");
  check("unwindAction=\"tapped:\"", "", "needs an action to unwind to");
  check("storyboardName=\"Other\" referencedIdentifier",
        "storyboardName=\"Other\" storyboardIdentifier=\"own\" "
        "referencedIdentifier",
        "\"storyboardIdentifier\"");
  check("storyboardName=\"Other\" id=\"c06-aa-aaa\"", "id=\"c06-aa-aaa\"",
        "needs the name of its storyboard");
  check("id=\"c05-aa-aaa\" sceneMemberID=\"viewController\"/>",
        "id=\"c05-aa-aaa\" sceneMemberID=\"viewController\"><connections>"
        "<segue destination=\"c04-aa-aaa\" kind=\"show\" id=\"next\"/>"
        "</connections></viewControllerPlaceholder>",
        "of a storyboard reference is not supported");
  // A storyboard has no variations, also none that take a view with a segue
  // away by default.
  check("</subviews>",
        "</subviews><variation key=\"default\"><mask key=\"subviews\"/>"
        "</variation>",
        "in a storyboard is not supported");
}

TEST("navigation and tab bar controllers that are not supported") {
  const std::string text = harness::readData("ios/tab-bar.storyboard");
  const auto check = [&](const std::string &from, const std::string &to,
                         const char *message) {
    ut::Context context(message);
    const harness::Result result = harness::compile(
        "x.storyboard", harness::change(text, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check("relationship=\"rootViewController\"",
        "relationship=\"viewControllers\"",
        "of a <navigationController> is not supported");
  check("id=\"r3-aa-aaa\"/>",
        "id=\"r3-aa-aaa\"/><segue destination=\"c07-aa-aaa\" "
        "kind=\"relationship\" relationship=\"rootViewController\" "
        "id=\"r9-aa-aaa\"/>",
        "with two root view controllers");
  // The controller of the second navigation controller is that of the first.
  {
    ut::Context context("twice in one NIB");
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(
            harness::change(text, "destination=\"c07-aa-aaa\"",
                            "destination=\"c06-aa-aaa\""),
            "id=\"c07-aa-aaa\"",
            "id=\"c07-aa-aaa\" storyboardIdentifier=\"Alone\""),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "twice in one NIB");
  }
  const size_t start = text.find("<navigationBar ");
  const size_t end = text.find("</navigationBar>", start) + 16;
  check(text.substr(start, end - start), "", "without a bar is not supported");
  check("<navigationBar key=\"navigationBar\" contentMode=\"scaleToFill\"",
        "<navigationBar key=\"navigationBar\" contentMode=\"center\"",
        "\"center\"");
  // The items are generated, no others are read.
  check("</tabBar>",
        "</tabBar><tabBarItem key=\"tabBarItem\" id=\"itm-aa-aaa\"/>",
        "<tabBarItem key=\"tabBarItem\"> is not supported");
}

TEST("a view controller as an object of a XIB") {
  // Apple's ibtool does not write it like the one of a storyboard.
  checkRefused(makeXib(Proxies + std::string("<viewController id=\"c\"/>")),
               "<viewController> as an object of a XIB");
}

TEST("connections of a storyboard that were not measured") {
  const std::string text = harness::readData("ios/connected.storyboard");
  const auto check = [&](const std::string &destination,
                         const std::string &message) {
    ut::Context context(destination);
    // An outlet of the controller, which is to 'destination' instead.
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(text, "destination=\"vie-ww-aaa\" id=\"o15-aa-aaa\"",
                        "destination=\"" + destination +
                            "\" id=\"o15-aa-aaa\""),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  // Apple's ibtool crashes on the first and drops the second.
  check("ctl-aa-aaa", "connects an object to itself");
  check("fr0", "<outlet> outside of the view of a controller");
  check("saf-aa-aaa", "needs a name and a destination");
  const harness::Result self = harness::compile(
      "x.storyboard",
      harness::change(text, "property=\"lead\" destination=\"con-aa-aaa\" "
                            "id=\"o7a-aa-aaa\"",
                      "property=\"lead\" destination=\"box-aa-aaa\" "
                      "id=\"o7a-aa-aaa\""),
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(self.status, 1);
  CHECK_CONTAINS(self.out, "connects an object to itself");

  // Connections of elements that become no object, of each kind and also
  // inside of an element that belongs to one.
  const std::string frame =
      "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"393\" height=\"852\"/>";
  for (const char *connection :
       {"<outlet property=\"peer\" destination=\"vie-ww-aaa\" id=\"bad\"/>",
        "<action selector=\"go:\" destination=\"ctl-aa-aaa\" id=\"bad\"/>",
        "<outletCollection property=\"peers\" destination=\"vie-ww-aaa\" "
        "id=\"bad\"/>"})
    for (const bool inside : {false, true}) {
      ut::Context context(connection);
      const std::string list =
          "<connections>" + std::string(connection) + "</connections>";
      const harness::Result result = harness::compile(
          "x.storyboard",
          harness::change(
              text, frame,
              inside ? "<rect key=\"frame\" x=\"0\" y=\"0\" "
                       "width=\"393\" height=\"852\">" +
                           list + "</rect>"
                     : frame + "<unknown>" + list + "</unknown>"),
          {"--target-device", "iphone", "--minimum-deployment-target",
           "17.0"});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.out, "which has no object in the NIB");
    }
}

TEST("objects beside a controller that were not measured") {
  const std::string text =
      harness::readData("ios/recognizers-beside.storyboard");
  const auto check = [&](const std::string &from, const std::string &to,
                         const std::string &message) {
    ut::Context context(to);
    const harness::Result result = harness::compile(
        "x.storyboard", harness::change(text, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check("<panGestureRecognizer id=\"ges-cc-ccc\">",
        "<view id=\"oth-aa-aaa\"/>\n<panGestureRecognizer id=\"ges-cc-ccc\">",
        "<view> is not supported in this scene");
  check("<panGestureRecognizer id=\"ges-cc-ccc\">",
        "<panGestureRecognizer customClass=\"Own\" id=\"ges-cc-ccc\">",
        "<panGestureRecognizer> is not supported in this scene");
  // Apple's ibtool keeps only one action without an event type.
  check("id=\"a4a-aa-aaa\"/>",
        "id=\"a4a-aa-aaa\"/><action selector=\"two:\" "
        "destination=\"ctl-aa-aaa\" id=\"a4b-aa-aaa\"/>",
        "is a second action of one object without an event type");
  // It drops this outlet.
  check("property=\"delegate\" destination=\"ctl-aa-aaa\" id=\"o2a-aa-aaa\"",
        "property=\"delegate\" destination=\"fr0\" id=\"o2a-aa-aaa\"",
        "<outlet> outside of the view of a controller");
  // Their order would give the recognizers different numbers.
  check("property=\"delegate\" destination=\"ctl-aa-aaa\" id=\"o5a-aa-aaa\"",
        "property=\"view\" destination=\"vie-ww-aaa\" id=\"o5a-aa-aaa\"",
        "Connections \"view\" that differ only in the object outside");
  check("<action selector=\"toggle:\"",
        "<outletCollection property=\"others\" "
        "destination=\"ges-aa-aaa\" collectionClass=\"NSMutableArray\" "
        "id=\"c1b-aa-aaa\"/><action selector=\"toggle:\"",
        "Several outlet collections that name different objects");
}

TEST("equal connections of objects of a view that are not views") {
  std::string collections;
  for (const std::string number : {"1", "2"})
    collections +=
        "<collectionView dataMode=\"none\" id=\"col-" + number +
        "\"><rect key=\"frame\" x=\"0\" y=\"0\" width=\"300\" "
        "height=\"100\"/><collectionViewFlowLayout "
        "key=\"collectionViewLayout\" id=\"flo-" +
        number + "\"><connections><outlet property=\"peer\" "
                 "destination=\"ctl-aa-aaa\" id=\"out-" +
        number + "\"/></connections></collectionViewFlowLayout>"
                 "</collectionView>";
  const harness::Result result = harness::compile(
      "x.storyboard",
      harness::change(harness::readData("ios/connection-order.storyboard"),
                      "</subviews><viewLayoutGuide",
                      collections + "</subviews><viewLayoutGuide"),
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "of equal objects that are not views");
}

TEST("font files that Apple's order or failure is not known for") {
  const std::string document = harness::readData("ios/custom-fonts.xib");
  const auto check = [&document](const char *from, const char *to,
                                 const char *message) {
    const harness::Result result = harness::compile(
        "x.xib", harness::change(document, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, message);
  };
  check("</customFonts>",
        "<array key=\"a.ttf\"><string>A</string></array></customFonts>",
        "Several font files");
  check("<string>Georgia</string></array>", "</array>",
        "without a name or without fonts");
  check("<array key=\"Georgia.ttf\">", "<array key=\"\">",
        "without a name or without fonts");
}

TEST("outlet collections whose numbers were not measured or change") {
  const std::string document =
      harness::readData("ios/collection-numbers.storyboard");
  const auto check = [&document](const char *from, const char *to) {
    const harness::Result result = harness::compile(
        "x.storyboard", harness::change(document, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "not supported in this arrangement");
  };
  // Only some labels of the controller are below that of the views.
  check("property=\"dividerViews\" destination=\"vie-ww-003n1\"",
        "property=\"textViews\" destination=\"vie-ww-003n1\"");
  // A second label among the views.
  check("property=\"gestureRecognizers\" destination=\"rec-aa-002\" "
        "appends=\"YES\"",
        "property=\"others\" destination=\"rec-aa-002\" "
        "collectionClass=\"NSMutableArray\"");
  // A collection of a recognizer, which only the controller may have.
  check("<tapGestureRecognizer numberOfTapsRequired=\"1\" "
        "id=\"rec-aa-001\"/>",
        "<tapGestureRecognizer numberOfTapsRequired=\"1\" "
        "id=\"rec-aa-001\"><connections><outletCollection "
        "property=\"buttons\" destination=\"vie-ww-001\" "
        "collectionClass=\"NSMutableArray\" id=\"oc9-001-001\"/>"
        "</connections></tapGestureRecognizer>");
}

// The editor check of an old toolsVersion knows every name of a system color.
TEST("a system color of an old storyboard is no color with components") {
  const std::string document =
      harness::readData("ios/old-system-color.storyboard");
  for (const char *name : {"systemColor", "xcode11CocoaTouchSystemColor",
                           "cocoaTouchSystemColor"}) {
    ut::Context context(name);
    const harness::Result result = harness::compile(
        "x.storyboard",
        harness::change(document, "xcode11CocoaTouchSystemColor=",
                        std::string(name) + "="),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 0);
  }
}

TEST("a content view without a rect of an old editor") {
  const std::string document = harness::change(
      makeXib(Proxies +
              std::string("<collectionViewCell id=\"c\">") +
              makeRect("0", "0", "100", "100") +
              "<collectionViewCellContentView key=\"contentView\" "
              "id=\"v\"/></collectionViewCell>"),
      "toolsVersion=\"24128\"", "toolsVersion=\"10117\"");
  checkRefused(document, "without a <rect>");
}

TEST("a safe area of a controller view without layout guides") {
  const harness::Result result = harness::compile(
      "x.storyboard",
      harness::change(harness::readData("ios/no-layout-guides.storyboard"),
                      "</subviews></view></viewController>",
                      "</subviews><viewLayoutGuide key=\"safeArea\" "
                      "id=\"saf-aa-001\"/></view></viewController>"),
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "needs a safe area if and only if");
}

TEST("constraints of another view that were not measured") {
  const std::string document =
      harness::readData("ios/constraint-owners.xib");
  const auto check = [&document](const char *from, const char *to) {
    const harness::Result result = harness::compile(
        "x.xib", harness::change(document, from, to),
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "belongs to another view");
  };
  // A constraint of one view alone on a view above it.
  check("firstItem=\"img-aa-001\" firstAttribute=\"width\" "
        "secondItem=\"img-aa-001\" secondAttribute=\"height\"",
        "firstItem=\"img-aa-001\" firstAttribute=\"width\"");
  // Size classes of one that would move.
  check("multiplier=\"4:3\" id=\"mv7-aa-001\"/>",
        "multiplier=\"4:3\" id=\"mv7-aa-001\"><variation "
        "key=\"heightClass=compact\" constant=\"1\"/></constraint>");
  // Size classes and masks of one between siblings that a view above holds.
  check("constant=\"10\" id=\"mv1-aa-001\"/>",
        "constant=\"10\" id=\"mv1-aa-001\"><variation "
        "key=\"heightClass=compact\" constant=\"1\"/></constraint>");
  check("</view></objects>",
        "<variation key=\"heightClass=compact\"><mask key=\"constraints\">"
        "<exclude reference=\"mv1-aa-001\"/></mask></variation>"
        "</view></objects>");
}

// Quadratic work took half a minute here.
TEST("many constraints that a view below takes are handled in time") {
  std::string constraints;
  for (int i = 0; i < 60000; ++i)
    constraints += makeConstraint(
        "c" + std::to_string(i),
        "placeholder=\"YES\" firstItem=\"v\" firstAttribute=\"width\" "
        "secondItem=\"v\" secondAttribute=\"height\"");
  const auto start = std::chrono::steady_clock::now();
  CHECK_EQ(compileXib(makeTree(makeView("v", "0", "0"), constraints)).status,
           0);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
}
