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

  // "<nib>: <kind> <property or selector>" of every connection.
  std::vector<std::string> getConnections() const {
    std::vector<std::string> all;
    for (const uikit::Archive &archive : storyboard.archives)
      for (const uikit::Connection &connection : archive.connections) {
        const char *kinds[] = {"outlet", "collection", "action", "segue"};
        const std::string *name = document::findValue(*connection.node,
                                                      "property");
        if (!name)
          name = document::findValue(*connection.node, "selector");
        all.push_back(archive.name + ": " + kinds[connection.kind] +
                      (name ? " " + *name : std::string()));
      }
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
    CHECK_EQ(harness::describeModel(model.storyboard),
             readLines(std::string("model/") + name + ".txt"));
  }
}

TEST("the connections of a view and its controller are in the view's NIB") {
  const Model model(makeConnected());
  CHECK(model.problems.empty());
  const std::vector<std::string> connections = {
      "bbb-bb-bbb-view-vbb-bb-bbb: outlet button",
      "bbb-bb-bbb-view-vbb-bb-bbb: action tap:"};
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
