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

// The model of storyboards of iOS: which NIBs there are, what Info.plist says
// and which connections each NIB has. The .txt files beside the storyboards of
// tests/data/model/ are what Apple's ibtool 27.3 makes of them.

#include <sstream>
#include <string>
#include <algorithm>
#include <vector>

#include "harness/model-lines.h"
#include "harness/nib-query.h"
#include "test-framework/test.h"
#include "uikit/storyboard.h"

namespace {

struct Model {
  document::Problems problems;
  document::Document document;
  uikit::Storyboard storyboard;

  explicit Model(const std::string &text) {
    REQUIRE(document.parse(util::toBytes(text), problems));
    REQUIRE(uikit::readStoryboard(document, problems, storyboard));
  }

  // The lines of describeObjects() about connections.
  std::vector<std::string> getConnections() const {
    std::vector<std::string> all;
    for (const std::string &line : harness::describeObjects(storyboard))
      if (line.compare(0, 11, "connection ") == 0)
        all.push_back(line);
    return all;
  }
};

std::vector<std::string> readLines(const std::string &name) {
  std::vector<std::string> lines;
  std::istringstream in(harness::readData(name));
  for (std::string line; std::getline(in, line);)
    lines.push_back(line);
  return lines;
}

// A button in a view with an outlet of the controller and an action to it, and
// a second scene with the same controller kind as a child of a tab bar.
std::string makeConnected() {
  std::string text = harness::readData("model/child.storyboard");
  text = harness::change(
      text, "<viewLayoutGuide key=\"safeArea\" id=\"vbb-bb-bbS\"/></view>",
      "<viewLayoutGuide key=\"safeArea\" id=\"vbb-bb-bbS\"/></view>"
      "<connections><outlet property=\"button\" destination=\"btn-aa-aaa\" "
      "id=\"out-aa-aaa\"/></connections>");
  return harness::change(
      text, "<autoresizingMask key=\"autoresizingMask\" widthSizable=\"YES\" "
            "heightSizable=\"YES\"/>",
      "<autoresizingMask key=\"autoresizingMask\" widthSizable=\"YES\" "
      "heightSizable=\"YES\"/><subviews><button id=\"btn-aa-aaa\">"
      "<connections><action selector=\"tap:\" destination=\"bbb-bb-bbb\" "
      "eventType=\"touchUpInside\" id=\"act-aa-aaa\"/></connections>"
      "</button></subviews>");
}

} // unnamed namespace

TEST("which NIBs a storyboard has and what its Info.plist says") {
  for (const char *name : {"unreachable", "noinitial", "unreachable-nav",
                           "reference", "child"}) {
    ut::Context context(name);
    const Model model(harness::readData(std::string("model/") + name +
                                        ".storyboard"));
    CHECK(model.problems.empty());
    std::vector<std::string> lines = harness::describeModel(model.storyboard);
    for (const std::string &line : harness::describeObjects(model.storyboard))
      lines.push_back(line);
    CHECK_EQ(lines, readLines(std::string("model/") + name + ".txt"));
  }
}

TEST("the connections of a view and its controller are in the view's NIB") {
  const Model model(makeConnected());
  CHECK(model.problems.empty());
  const std::vector<std::string> connections = {
      "connection bbb-bb-bbb-view-vbb-bb-bbb outlet button bbb-bb-bbb "
      "btn-aa-aaa",
      "connection bbb-bb-bbb-view-vbb-bb-bbb action tap: btn-aa-aaa "
      "bbb-bb-bbb"};
  CHECK_EQ(model.getConnections(), connections);
}

TEST("two outlets of one object with the same name are a problem") {
  const Model model(harness::change(
      makeConnected(), "id=\"out-aa-aaa\"/>",
      "id=\"out-aa-aaa\"/><outlet property=\"button\" "
      "destination=\"btn-aa-aaa\" id=\"two-aa-aaa\"/>"));
  REQUIRE(model.problems.get().size() == 1);
  CHECK_CONTAINS(model.problems.get()[0].message, "second outlet \"button\"");
}

TEST("names that two NIBs would have") {
  const std::string text = harness::readData("model/noinitial.storyboard");
  Model same(harness::change(text, "storyboardIdentifier=\"Navigation\"",
                             "storyboardIdentifier=\"First\""));
  REQUIRE(same.problems.get().size() == 1);
  CHECK_CONTAINS(same.problems.get()[0].message,
                 "Two view controllers with the name \"First\"");
}

TEST("a child of two segues has two places, a child of itself is a problem") {
  const std::string text = harness::readData("model/child.storyboard");
  const Model twice(harness::change(
      text, "id=\"s1a-aa-aaa\"/>",
      "id=\"s1a-aa-aaa\"/><segue destination=\"bbb-bb-bbb\" "
      "kind=\"relationship\" relationship=\"viewControllers\" "
      "id=\"s2a-aa-aaa\"/>"));
  CHECK(twice.problems.empty());
  const uikit::Archive *archive = twice.storyboard.findArchive(
      uikit::Archive::CONTROLLER, twice.storyboard.initial);
  REQUIRE(archive);
  REQUIRE(archive->topLevel.size() > 2);
  CHECK(archive->topLevel[0].kind == uikit::TopObject::CHILD_PLACEHOLDER);
  CHECK(archive->topLevel[1].kind == uikit::TopObject::CHILD_PLACEHOLDER);
  CHECK(archive->topLevel[2].kind == uikit::TopObject::FILES_OWNER);

  const Model cycle(harness::change(
      text, "</view></viewController>",
      "</view><connections><segue destination=\"aaa-aa-aaa\" "
      "kind=\"relationship\" relationship=\"viewControllers\" "
      "id=\"s2a-aa-aaa\"/></connections></viewController>"));
  REQUIRE(!cycle.problems.empty());
  CHECK_CONTAINS(cycle.problems.get()[0].message, "its own child");
}

TEST("the objects beside an inlined child are at the top of its parent's NIB") {
  const Model model(harness::change(
      harness::readData("model/child.storyboard"), "id=\"fr1\" "
      "sceneMemberID=\"firstResponder\"/>",
      "id=\"fr1\" sceneMemberID=\"firstResponder\"/>"
      "<tapGestureRecognizer id=\"tap-aa-aaa\"/>"));
  CHECK(model.problems.empty());
  const std::vector<std::string> lines =
      harness::describeObjects(model.storyboard);
  CHECK(std::find(lines.begin(), lines.end(),
                  "top UITabBarController-aaa-aa-aaa object tap-aa-aaa") !=
        lines.end());
}

TEST("the segues of a controller come before those of the elements in it") {
  const std::string text = harness::change(
      makeConnected(), "id=\"out-aa-aaa\"/>",
      "id=\"out-aa-aaa\"/><segue destination=\"bbb-bb-bbb\" kind=\"show\" "
      "id=\"own-aa-aaa\"/>");
  const Model model(harness::change(
      text, "eventType=\"touchUpInside\" id=\"act-aa-aaa\"/>",
      "eventType=\"touchUpInside\" id=\"act-aa-aaa\"/>"
      "<segue destination=\"bbb-bb-bbb\" kind=\"show\" id=\"sub-aa-aaa\"/>"));
  CHECK(model.problems.empty());
  std::vector<std::string> ids;
  for (const uikit::Segue &segue : model.storyboard.segues)
    if (!segue.relationship)
      ids.push_back(segue.node->getID());
  const std::vector<std::string> expected = {"own-aa-aaa", "sub-aa-aaa"};
  CHECK_EQ(ids, expected);
}
