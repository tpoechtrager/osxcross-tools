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

// The tolerance of frames: what it takes, and what stays a difference.

#include <string>
#include <utility>
#include <vector>

#include "common/base/util/file.h"
#include "common/formats/resources/nib-encoder.h"
#include "harness/compare.h"
#include "nib/class-rules.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The frame value of a view: its key and text.
typedef std::pair<std::string, std::string> Value;
typedef std::vector<Value> Values;

const Value Full("NSFrameSize", "{200, 100}");
const Value One("NSFrame", "{{10, 20}, {30, 40}}");
const Value Two("NSFrame", "{{50, 60}, {70, 8}}");

// A XIB of a view with two subviews that have these frames, and 'constraint'.
std::string makeDocument(const std::string &constraint,
                         bool secondSubview = true) {
  std::string text =
      "<document type=\"com.apple.InterfaceBuilder3.Cocoa.XIB\">"
      "<objects><view id=\"a\">"
      "<rect key=\"frame\" x=\"0.0\" y=\"0.0\" width=\"200\" height=\"100\"/>"
      "<subviews><view id=\"b\">"
      "<rect key=\"frame\" x=\"10\" y=\"20\" width=\"30\" height=\"40\"/>"
      "</view>";
  if (secondSubview)
    text += "<view id=\"c\">"
            "<rect key=\"frame\" x=\"50\" y=\"60\" width=\"70\" "
            "height=\"8\"/></view>";
  return text + "</subviews><constraints>" + constraint +
         "</constraints></view></objects></document>";
}

// A NIB with the view of the first value and the others as its subviews. A
// value without a key makes an object that is no view in NSObjectsKeys.
void makeNib(const std::string &path, const Values &frames,
             const std::string &subviewClass = "NSView") {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 1000);
  resources::Object *data = graph.make("NSIBObjectData", "NSIBObjectData");
  resources::Object *objects = graph.list("NSArray");
  resources::Object *subviews = graph.list("NSMutableArray");
  resources::Object *root = nullptr;
  for (const Value &frame : frames) {
    const std::string name = root ? subviewClass : "NSView";
    resources::Object *view = graph.make(name, name);
    view->setInteger("NSvFlags", 256);
    view->setObject(frame.first, graph.text("NSString", frame.second));
    objects->append(view);
    if (root) {
      view->setObject("NSSuperview", root);
      subviews->append(view);
    } else {
      root = view;
      root->setObject("NSSubviews", subviews);
    }
  }
  data->setObject("NSObjectsKeys", objects);
  resources::Object *top = graph.make("NSObject", "NSObject");
  top->setObject("IB.objectdata", data);
  util::Bytes bytes;
  REQUIRE(resources::encodeNib(graph, *top, resources::NIB_APPKIT, bytes,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(bytes)));
}

harness::Comparison compare(const Values &apple, const Values &ours,
                            const std::string &document,
                            const std::string &subviewClass = "NSView") {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  std::string xib;
  makeNib(a, apple, subviewClass);
  makeNib(b, ours, subviewClass);
  if (!document.empty()) {
    xib = ut::tmpDir() + "/a.xib";
    REQUIRE(ut::writeFile(xib, document));
  }
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison, xib);
  return comparison;
}

const char *const Constraint = "<constraint id=\"d\"/>";

// As many frames as the document of the three views has, on other elements.
std::string makeAmbiguous() {
  std::string text = makeDocument(Constraint);
  const size_t second = text.rfind("<rect");
  const size_t end = text.find("/>", second) + 2;
  const std::string rect = text.substr(second, end - second);
  text.erase(second, end - second);
  text.insert(text.find("<rect", text.find("<subviews>")), rect);
  return text;
}

} // unnamed namespace

TEST("other frames of Apple's are tolerated for a document with constraints") {
  const Values ours = {Full, One, Two};
  // Another size, and each of the two keys for the other one.
  const Values apple = {{"NSFrame", "{{1, 0}, {200, 100}}"},
                        {"NSFrameSize", "{31, 40}"},
                        {"NSFrame", "{{50, 60}, {70, 9}}"}};
  const harness::Comparison comparison =
      compare(apple, ours, makeDocument(Constraint));
  CHECK(comparison.same());
  CHECK_EQ(comparison.tolerated.at("frames"), 3u);
  CHECK(!compare(apple, ours, "").same());
}

TEST("only the frames of the document are tolerated") {
  const Values apple = {Full, {"NSFrame", "{{11, 20}, {30, 40}}"},
                        {"NSFrame", "{{51, 60}, {70, 8}}"}};
  const struct {
    const char *name;
    Values ours;
    std::string document;
  } rows[] = {
      {"exchanged", {Full, Two, One}, makeDocument(Constraint)},
      {"zeros", {Full, {"NSFrameSize", "{0, 0}"}, Two},
       makeDocument(Constraint)},
      {"a little off", {Full, {"NSFrame", "{{10, 20.5}, {30, 40}}"}, Two},
       makeDocument(Constraint)},
      {"wrong key",
       {{"NSFrame", "{{0, 0}, {200, 100}}"}, One, Two},
       makeDocument(Constraint)},
      {"a view without element", {Full, One, Two},
       makeDocument(Constraint, /*secondSubview=*/false)},
      {"size key for another origin",
       {Full, {"NSFrameSize", "{30, 40}"}, Two}, makeDocument(Constraint)},
      {"text after the frame",
       {Full, {"NSFrame", "{{10, 20}, {30, 40}}x"}, Two},
       makeDocument(Constraint)},
      {"numbers only", {Full, {"NSFrame", "10 20 30 40"}, Two},
       makeDocument(Constraint)},
      {"a hexadecimal number", {Full, {"NSFrame", "{{10, 20}, {0x1e, 40}}"},
                                Two}, makeDocument(Constraint)},
      {"a number with a point", {Full, {"NSFrame", "{{10, 20}, {30.0, 40}}"},
                                 Two}, makeDocument(Constraint)},
      {"two frames in one element and none in another", {Full, One, Two},
       makeAmbiguous()},
      {"placeholders only", {Full, One, Two},
       makeDocument("<constraint id=\"d\" placeholder=\"YES\"/>")},
      {"no constraint", {Full, One, Two}, makeDocument("")},
  };
  for (const auto &row : rows) {
    ut::Context context(row.name);
    Values reference = apple;
    if (row.name == std::string("wrong key"))
      reference[0] = {"NSFrame", "{{1, 0}, {200, 100}}"};
    CHECK(!compare(reference, row.ours, row.document).same());
  }
}

TEST("a view that the document has in no other view has none") {
  const std::string document =
      "<document type=\"com.apple.InterfaceBuilder3.Cocoa.XIB\">"
      "<objects><view id=\"a\">"
      "<rect key=\"frame\" x=\"0.0\" y=\"0.0\" width=\"200\" "
      "height=\"100\"/>" +
      std::string(Constraint) + "</view></objects></document>";
  const Value apple("NSFrame", "{{1, 0}, {200, 100}}");
  CHECK(compare({apple}, {Full}, document).same());
  CHECK(!compare({apple, One}, {Full, One}, document).same());
}

TEST("a frame is given to an object of the class of its element only") {
  const Values ours = {Full, One, Two};
  const Values apple = {Full, {"NSFrame", "{{11, 20}, {30, 40}}"}, Two};
  CHECK(compare(apple, ours, makeDocument(Constraint)).same());
  CHECK(!compare(apple, ours, makeDocument(Constraint), "NSBox").same());
}
