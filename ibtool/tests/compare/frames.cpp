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

// A NIB with a view for each value, in NSObjectsKeys.
void makeNib(const std::string &path, const Values &frames) {
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  resources::Graph graph(rules, 1000);
  resources::Object *data = graph.make("NSIBObjectData", "NSIBObjectData");
  resources::Object *views = graph.list("NSArray");
  for (const Value &frame : frames) {
    resources::Object *view = graph.make("NSView", "NSView");
    view->setInteger("NSvFlags", 256);
    view->setObject(frame.first, graph.text("NSString", frame.second));
    views->append(view);
  }
  data->setObject("NSObjectsKeys", views);
  resources::Object *root = graph.make("NSObject", "NSObject");
  root->setObject("IB.objectdata", data);
  util::Bytes bytes;
  REQUIRE(resources::encodeNib(graph, *root, resources::NIB_APPKIT, bytes,
                               error));
  REQUIRE(ut::writeFile(path, util::toString(bytes)));
}

harness::Comparison compare(const Values &apple, const Values &ours,
                            const std::string &document) {
  const std::string a = ut::tmpDir() + "/a.nib", b = ut::tmpDir() + "/b.nib";
  std::string xib;
  makeNib(a, apple);
  makeNib(b, ours);
  if (!document.empty()) {
    xib = ut::tmpDir() + "/a.xib";
    REQUIRE(ut::writeFile(xib, document));
  }
  harness::Comparison comparison;
  harness::compareProducts(a, b, comparison, xib);
  return comparison;
}

const char *const Constraint = "<constraint id=\"d\"/>";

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
