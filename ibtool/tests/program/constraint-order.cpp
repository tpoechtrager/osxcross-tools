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
         "<customObject id=\"-2\" userLabel=\"File's Owner\" "
         "customClass=\"Controller\"/>"
         "<customObject id=\"-1\" userLabel=\"First Responder\" "
         "customClass=\"FirstResponder\"/>"
         "<customObject id=\"-3\" userLabel=\"Application\" "
         "customClass=\"NSObject\"/>"
         "<window title=\"W\" id=\"win-1\"><windowStyleMask "
         "key=\"styleMask\" titled=\"YES\"/><rect key=\"contentRect\" "
         "x=\"283\" y=\"311\" width=\"700\" height=\"500\"/>"
         "<rect key=\"screenRect\" x=\"0\" y=\"0\" width=\"1440\" "
         "height=\"877\"/>"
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
         "translatesAutoresizingMaskIntoConstraints=\"NO\" identifier=\"" + id +
         "\" id=\"" + id + "\"><rect key=\"frame\" x=\"" + x + "\" y=\"" + y +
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

// The identifiers of the second items of the constraints of the only view that
// has some, in the order of the archive.
std::string readOrder() {
  const resources::NibArchive archive = harness::readNib("menu.nib");
  const auto find = [&](size_t object, const std::string &key) {
    for (const auto &value : archive.objects[object].values)
      if (archive.keys[value.key] == key)
        return &value;
    return static_cast<const resources::NibArchive::Value *>(nullptr);
  };
  std::string order;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const auto *list = find(i, "NSViewConstraints");
    if (!list)
      continue;
    for (const auto &item : archive.objects[list->integer].values) {
      if (item.type != resources::NibArchive::OBJECT)
        continue;
      const auto *second = find(item.integer, "NSSecondItem");
      REQUIRE(second);
      order += harness::get(archive, second->integer, "NSReuseIdentifierKey") +
               " ";
    }
  }
  return order;
}

struct Box {
  const char *x, *y, *width, *height;
};

// A view and two others, with a constraint from the first to each of them.
struct Lines {
  Box common, one, two;
  const char *attribute;
  const char *extra; // further attributes of both constraints
};

std::string makeLines(const Lines &lines) {
  std::string views, constraints;
  const Box *const boxes[] = {&lines.common, &lines.one, &lines.two};
  for (size_t i = 0; i < 3; ++i)
    views += makeView("v-" + std::to_string(i), boxes[i]->x, boxes[i]->y,
                      boxes[i]->width, boxes[i]->height);
  for (size_t i = 1; i < 3; ++i)
    constraints += "<constraint firstItem=\"v-0\" firstAttribute=\"" +
                   std::string(lines.attribute) + "\" secondItem=\"v-" +
                   std::to_string(i) + "\" secondAttribute=\"" +
                   lines.attribute + "\" " + lines.extra + " id=\"c-" +
                   std::to_string(i) + "\"/>";
  return makeDocument(views, constraints);
}

const Box Common = {"200", "100", "80", "30"};
const Box Left = {"20", "100", "80", "30"};
const Box Right = {"450", "100", "80", "30"};
const Box Below = {"200", "20", "80", "30"};
const Box Above = {"200", "400", "80", "30"};

// 'document' with its three views and their constraints in 'element'.
std::string putInto(const std::string &document, const std::string &element,
                    const std::string &attributes) {
  const std::string open = "<" + element + " id=\"own\" " + attributes +
                           "><rect key=\"frame\" x=\"0\" y=\"0\" "
                           "width=\"700\" height=\"500\"/><subviews>";
  std::string result =
      harness::change(document, "<subviews>", "<subviews>" + open);
  const size_t list = result.find("<constraints>");
  const size_t end = result.find("</constraints>") + 14;
  const std::string constraints = result.substr(list, end - list);
  result.erase(list, end - list);
  return harness::change(result, "</subviews>",
                         "</subviews>" + constraints + "</" + element +
                             "></subviews>");
}

} // unnamed namespace

TEST("the identifier of a view comes before its mask flag") {
  // The order of Apple's ibtool 27.3 for all views that have both.
  const std::string document = makeDocument(
      makeView("v", "10", "10", "80", "30") +
          "<imageView identifier=\"i\" "
          "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"i\">"
          "<rect key=\"frame\" x=\"10\" y=\"50\" width=\"32\" "
          "height=\"32\"/><imageCell key=\"cell\" "
          "image=\"NSGoLeftTemplate\" id=\"ic\"/></imageView>"
          "<progressIndicator identifier=\"p\" maxValue=\"100\" "
          "style=\"bar\" translatesAutoresizingMaskIntoConstraints=\"NO\" "
          "id=\"p\"><rect key=\"frame\" x=\"10\" y=\"100\" "
          "width=\"100\" height=\"20\"/></progressIndicator>"
          "<slider identifier=\"s\" "
          "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"s\">"
          "<rect key=\"frame\" x=\"10\" y=\"150\" width=\"100\" "
          "height=\"19\"/><sliderCell key=\"cell\" maxValue=\"1\" "
          "id=\"sc\"/></slider>",
      "<constraint firstItem=\"v\" firstAttribute=\"width\" "
      "constant=\"80\" id=\"c-1\"/><constraint firstItem=\"i\" "
      "firstAttribute=\"width\" constant=\"32\" id=\"c-2\"/>"
      "<constraint firstItem=\"p\" firstAttribute=\"width\" "
      "constant=\"100\" id=\"c-3\"/><constraint firstItem=\"s\" "
      "firstAttribute=\"width\" constant=\"100\" id=\"c-4\"/>");
  CHECK_EQ(compile(document).status, 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  size_t count = 0;
  for (const auto &object : archive.objects) {
    size_t identifier = 0, flag = 0;
    for (size_t i = 0; i < object.values.size(); ++i) {
      const std::string &key = archive.keys[object.values[i].key];
      if (key == "NSReuseIdentifierKey")
        identifier = i + 1;
      if (key == "NSDoNotTranslateAutoresizingMask")
        flag = i + 1;
    }
    if (identifier && flag) {
      CHECK(identifier < flag);
      ++count;
    }
  }
  CHECK_EQ(count, static_cast<size_t>(4));
}

TEST("views in line with a view have the order of their distances") {
  const Lines rows[] = {
      {Common, Left, Right, "width", ""},
      {Common, Left, Right, "top", "priority=\"250\""},
      {Common, Left, Right, "centerY", "relation=\"lessThanOrEqual\""},
      {Common, Below, Above, "height", ""},
      {Common, Below, Above, "leading", "relation=\"greaterThanOrEqual\""},
      // A point apart, and fractions.
      {Common, {"100", "100", "80", "30"}, {"301", "100", "80", "30"}, "width",
       ""},
      {{"200.5", "100", "80", "30"}, {"100.25", "100", "80", "30"}, Right,
       "width", ""},
  };
  for (const Lines &row : rows) {
    ut::Context context(std::string(row.attribute) + " " + row.extra);
    const harness::Result result = compile(makeLines(row));
    CHECK_EQ(result.status, 0);
  }
  CHECK_EQ(compile(putInto(makeLines(rows[0]), "customView", "")).status, 0);
}

TEST("views in line that differ in size or place have an order") {
  // Apple's ibtool 27.3 gave the same files, with the orders here.
  const struct {
    const char *what;
    Lines lines;
    const char *order;
  } rows[] = {
      {"a higher common view",
       {{"200", "100", "80", "31"}, Left, Right, "width", ""},
       "v-2 v-1 "},
      {"a wider other view",
       {Common, {"20", "100", "81", "30"}, Right, "width", ""},
       "v-2 v-1 "},
      {"not in a row",
       {Common, {"20", "101", "80", "30"}, Right, "width", ""},
       "v-2 v-1 "},
      {"a column for the width", {Common, Below, Above, "width", ""},
       "v-2 v-1 "},
      {"a row for the height", {Common, Left, Right, "height", ""},
       "v-2 v-1 "},
      {"a multiplier",
       {Common, Left, Right, "width", "multiplier=\"2\""},
       "v-2 v-1 "},
      {"a constant", {Common, Left, Right, "width", "constant=\"1\""},
       "v-2 v-1 "},
      {"a column with one distance",
       {Common, {"200", "20", "80", "30"}, {"200", "180", "80", "30"},
        "height", ""},
       "v-1 v-2 "},
      {"fractions around a view in the middle",
       {{"200.1", "100", "80", "30"}, {"100.1", "100", "80", "30"},
        {"300.1", "100", "80", "30"}, "width", ""},
       "v-2 v-1 "},
      {"distances less than a point apart",
       {Common, {"100", "100", "80", "30"}, {"300.5", "100", "80", "30"},
        "width", ""},
       "v-2 v-1 "},
      {"a view at the place of the common one",
       {Common, Common, Right, "width", ""},
       "v-2 v-1 "},
      {"a view less than a point from it",
       {Common, {"200.5", "100", "80", "30"}, Right, "width", ""},
       "v-2 v-1 "},
  };
  for (const auto &row : rows) {
    ut::Context context(row.what);
    CHECK_EQ(compile(makeLines(row.lines)).status, 0);
    CHECK_EQ(readOrder(), row.order);
  }
  const std::string document = makeLines({Common, Left, Right, "width", ""});
  CHECK_EQ(compile(putInto(document, "visualEffectView", "")).status, 0);
  CHECK_EQ(readOrder(), "v-2 v-1 ");
}

TEST("views in line that were not measured have no order") {
  const std::string document = makeLines({Common, Left, Right, "width", ""});
  checkUnknown(putInto(document, "stackView", ""));
  // Another element than a custom view.
  std::string other = document;
  const size_t at = other.rfind("<customView", other.find("id=\"v-2\""));
  other.replace(at, 11, "<view");
  const size_t end = other.find("</customView>", at);
  other.replace(end, 13, "</view>");
  checkUnknown(other);
  // Centers that meet, with a constant in only one of the two constraints.
  std::string centers;
  for (const char *attributes : {"id=\"c-1\"", "constant=\"1\" id=\"c-2\""})
    centers += std::string("<constraint firstItem=\"v-1\" "
                           "firstAttribute=\"centerX\" secondItem=\"v-2\" "
                           "secondAttribute=\"centerX\" ") +
               attributes + "/>";
  checkUnknown(makeDocument(makeView("v-1", "10", "100", "20", "30") +
                                makeView("v-2", "10.25", "200", "20", "30"),
                            centers));
}

TEST("a symbolic constant at a guide is that of the view around it") {
  const auto space = [](const std::string &first, const std::string &second,
                        const std::string &item) {
    const std::string views =
        makeView("v-1", "20", "100", "80", "30") +
        "<customView translatesAutoresizingMaskIntoConstraints=\"NO\" "
        "id=\"v-2\"><rect key=\"frame\" x=\"200\" y=\"100\" "
        "width=\"200\" height=\"100\"/><subviews>" +
        makeView("v-3", "20", "10", "80", "30") + "</subviews></customView>";
    return compile(harness::change(
        makeDocument(views, "<constraint firstItem=\"g\" firstAttribute=\"" +
                                first + "\" secondItem=\"" + item +
                                "\" secondAttribute=\"" + second +
                                "\" symbolic=\"YES\" id=\"c\"/>"),
        "<constraints>",
        "<viewLayoutGuide key=\"safeArea\" id=\"g\"/><constraints>"));
  };
  CHECK_EQ(space("leading", "leading", "v-1").status, 0);
  for (const auto &result : {space("leading", "trailing", "v-1"),
                             space("leading", "leading", "v-3")}) {
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "is not of a supported kind");
  }
}

TEST("a symbolic constant that Apple's ibtool fails on is refused") {
  // Between views beside each other, only a space has a known constant.
  const harness::Result result = compile(
      makeLines({Common, Left, Right, "top", "symbolic=\"YES\""}));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is not of a supported kind");
}

TEST("numbers too large for exact sums have no order") {
  // A place that is not a number: two sums that overflow against each other.
  const std::string nested =
      "<customView translatesAutoresizingMaskIntoConstraints=\"NO\" "
      "id=\"n\"><rect key=\"frame\" x=\"0\" y=\"1e308\" width=\"400\" "
      "height=\"1e308\"/><subviews>" +
      makeView("a", "10", "-1e308", "5", "10") + "</subviews></customView>" +
      "<customView translatesAutoresizingMaskIntoConstraints=\"NO\" "
      "id=\"m\"><rect key=\"frame\" x=\"0\" y=\"0\" width=\"400\" "
      "height=\"400\"/><subviews>" +
      makeView("b", "20", "10", "5", "10") +
      makeView("e", "30", "40", "5", "10") + "</subviews></customView>" +
      makeView("o", "50", "50", "100", "10");
  std::string spaces;
  for (const char *item : {"a", "b", "e"})
    spaces += std::string("<constraint firstItem=\"o\" "
                          "firstAttribute=\"leading\" secondItem=\"") +
              item + "\" secondAttribute=\"trailing\" id=\"c-" + item +
              "\"/>";
  checkUnknown(makeDocument(nested, spaces));
  // Distances whose squares are infinite.
  const std::string width =
      "<constraint firstItem=\"v-1\" firstAttribute=\"width\" "
      "constant=\"1\" id=\"c-1\"/><constraint firstItem=\"v-2\" "
      "firstAttribute=\"width\" constant=\"1\" id=\"c-2\"/>";
  checkUnknown(makeDocument(makeView("v-1", "0", "-2e155", "5", "10") +
                                makeView("v-2", "0", "-1e155", "5", "10"),
                            width));
  // Starts whose squared distances round to one number.
  checkUnknown(makeLines({{"0", "0", "5", "10"},
                          {"134217728", "490", "5", "10"},
                          {"134217728", "489", "5", "10"},
                          "top",
                          ""}));
}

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

TEST("a split view that constraints place without a size is refused") {
  const std::string views =
      "<splitView dividerStyle=\"thin\" vertical=\"YES\" "
      "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"s\">"
      "<rect key=\"frame\" x=\"20\" y=\"20\" width=\"201\" height=\"100\"/>"
      "<subviews><customView id=\"p\"><rect key=\"frame\" x=\"0\" y=\"0\" "
      "width=\"100\" height=\"100\"/></customView><customView id=\"q\">"
      "<rect key=\"frame\" x=\"101\" y=\"0\" width=\"100\" height=\"100\"/>"
      "</customView></subviews><holdingPriorities><real value=\"250\"/>"
      "<real value=\"250\"/></holdingPriorities></splitView>";
  const auto edge = [](const std::string &attribute, const std::string &value) {
    return "<constraint firstItem=\"s\" firstAttribute=\"" + attribute +
           "\" secondItem=\"vie-1\" secondAttribute=\"" + attribute +
           "\" constant=\"" + value + "\" id=\"" + attribute + "\"/>";
  };
  const std::string one = edge("leading", "20");
  const std::string width = "<constraint firstItem=\"s\" "
                            "firstAttribute=\"width\" constant=\"201\" "
                            "id=\"w\"/>";
  const struct {
    std::string constraints;
    const char *target;
    int status;
  } rows[] = {{one, "14.0", 1},
              {one, "15.0", 0},
              {one + width, "14.0", 0},
              {one + edge("trailing", "-479"), "14.0", 0},
              {edge("top", "380"), "14.0", 0}};
  for (const auto &row : rows) {
    ut::Context context(row.constraints + " " + row.target);
    const harness::Result result = harness::compile(
        "lines.xib", makeDocument(views, row.constraints),
        {"--target-device", "mac", "--minimum-deployment-target", row.target});
    CHECK_EQ(result.status, row.status);
    if (row.status)
      CHECK_CONTAINS(result.out, "that do not give its size");
  }
}
