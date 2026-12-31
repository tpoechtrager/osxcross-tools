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

// Changed input that needs more than one attribute or one look into the NIB:
// each test names the property that has to change.

#include <string>
#include <vector>

#include "harness/nib-query.h"
#include "test-framework/test.h"

using harness::change;
using harness::readData;
using resources::NibArchive;

namespace {

const char *const ViewNib = "vc0-00-001-view-vw0-00-001.nib";

// Compiles the launch screen and gives the NIB of its view. 'file' is that of
// one system in the folder of a NIB, "" if there is only one.
NibArchive compileView(const std::string &name, const std::string &text,
                       const char *deployment, const std::string &file = "") {
  const harness::Result result = harness::compile(
      name, text,
      {"--target-device", "iphone", "--minimum-deployment-target",
       deployment});
  REQUIRE(result.status == 0);
  const std::string folder =
      name.substr(0, name.find('.')) + ".storyboardc/";
  return harness::readNib(folder + ViewNib +
                          (file.empty() ? "" : "/" + file));
}

// The value of 'key' in each object of the class.
std::vector<std::string> getAll(const NibArchive &archive,
                                const std::string &className,
                                const std::string &key) {
  std::vector<std::string> values;
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (archive.classes[archive.objects[i].classIndex].name == className)
      values.push_back(harness::get(archive, i, key));
  return values;
}

// "UIImageView.9 UILayoutGuide.9" for each constraint.
std::vector<std::string> getConstraints(const NibArchive &archive) {
  const auto first = getAll(archive, "NSLayoutConstraint", "NSFirstItem");
  const auto attribute =
      getAll(archive, "NSLayoutConstraint", "NSFirstAttribute");
  const auto second = getAll(archive, "NSLayoutConstraint", "NSSecondItem");
  const auto other =
      getAll(archive, "NSLayoutConstraint", "NSSecondAttribute");
  std::vector<std::string> constraints;
  for (size_t i = 0; i < first.size(); ++i)
    constraints.push_back(first[i] + "." + attribute[i] + " " + second[i] +
                          "." + other[i]);
  return constraints;
}

size_t count(const std::vector<std::string> &values,
             const std::string &value) {
  size_t found = 0;
  for (const std::string &entry : values)
    found += entry == value;
  return found;
}

} // unnamed namespace

TEST("without a device the size of the view counts from iOS 17 on") {
  std::string text = readData("launch/colors.storyboard");
  const size_t device = text.find("<device ");
  REQUIRE(device != std::string::npos);
  text.erase(device, text.find('\n', device) - device);
  const std::string wider = change(text, "width=\"414\"", "width=\"415\"");
  for (const char *deployment : {"12.0", "17.0"}) {
    ut::Context context(deployment);
    const NibArchive one = compileView("colors.storyboard", text, deployment);
    const NibArchive other =
        compileView("colors.storyboard", wider, deployment);
    const bool own = std::string(deployment) == "17.0";
    // The first view is that of the controller.
    for (const char *key : {"UIBounds", "UICenter"}) {
      ut::Context which(key);
      CHECK_EQ(getAll(one, "UIView", key).at(0) !=
                   getAll(other, "UIView", key).at(0),
               own);
    }
  }
}

TEST("a renamed image and a renamed named color") {
  std::string text = readData("launch/safearea.storyboard");
  text = change(text, "image=\"Logo\"", "image=\"Other\"");
  text = change(text, "<image name=\"Logo\"", "<image name=\"Other\"");
  CHECK_EQ(getAll(compileView("safearea.storyboard", text, "17.0"),
                  "UIImageNibPlaceholder", "UIResourceName")
               .at(0),
           "Other");

  text = readData("launch/named.storyboard");
  text = change(text, "name=\"Background\"/>", "name=\"Other\"/>");
  text = change(text, "<namedColor name=\"Background\">",
                "<namedColor name=\"Other\">");
  for (const char *deployment : {"12.0", "17.0"}) {
    ut::Context context(deployment);
    const NibArchive view = compileView(
        "named.storyboard", text, deployment,
        std::string(deployment) == "12.0" ? "runtime.nib" : "");
    CHECK_EQ(getAll(view, "UIColor", "UIDynamicCatalogName").at(0), "Other");
  }
}

TEST("another item and other attributes of a constraint") {
  const std::string name = "safearea.storyboard";
  const std::string text = readData("launch/" + name);
  const std::vector<std::string> before =
      getConstraints(compileView(name, text, "17.0"));
  CHECK_EQ(count(before, "UIImageView.10 UILayoutGuide.10"), 1u);
  CHECK_EQ(count(before, "UIImageView.7 UIImageView.8"), 1u);

  // The view instead of its safe area.
  const std::string item = change(
      text, "secondItem=\"saf-00-001\" secondAttribute=\"centerY\"",
      "secondItem=\"vw0-00-001\" secondAttribute=\"centerY\"");
  const std::vector<std::string> other =
      getConstraints(compileView(name, item, "17.0"));
  CHECK_EQ(count(other, "UIImageView.10 UIView.10"), 1u);
  CHECK_EQ(count(other, "UIImageView.10 UILayoutGuide.10"), 0u);

  const std::string attributes = change(
      text,
      "firstAttribute=\"width\" secondItem=\"img-00-001\" "
      "secondAttribute=\"height\"",
      "firstAttribute=\"height\" secondItem=\"img-00-001\" "
      "secondAttribute=\"width\"");
  const std::vector<std::string> swapped =
      getConstraints(compileView(name, attributes, "17.0"));
  CHECK_EQ(count(swapped, "UIImageView.8 UIImageView.7"), 1u);
  CHECK_EQ(count(swapped, "UIImageView.7 UIImageView.8"), 0u);
}
