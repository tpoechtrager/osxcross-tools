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

// Placeholder constraints and collection view cells in XIBs of iOS.

#include <string>

#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

const char *const Untranslated =
    "UIViewDoesNotTranslateAutoresizingMaskIntoConstraints";

std::string makeRect() {
  return "<rect key=\"frame\" x=\"0.0\" y=\"0.0\" width=\"100\" "
         "height=\"100\"/>";
}

std::string makeXib(const std::string &top) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"24128\" "
         "targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "useTraitCollections=\"YES\" useSafeAreas=\"YES\" "
         "colorMatched=\"YES\">\n" IOS_DEPENDENCIES "<objects>"
         "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
         "<placeholder placeholderIdentifier=\"IBFirstResponder\" "
         "id=\"-2\"/>" +
         top + "</objects>\n</document>\n";
}

std::string makeSubview(const std::string &id) {
  return "<view translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"" + id +
         "\">" + makeRect() + "</view>";
}

std::string makePlaceholder(const std::string &items) {
  return "<constraints><constraint placeholder=\"YES\" " + items +
         " constant=\"5\" id=\"c\"/></constraints>";
}

// The objects of the NIB that have 'key'.
size_t countKeys(const std::string &document, const char *key,
                 const char *target = "17.0") {
  ut::Context context(document);
  const harness::Result result = harness::compile(
      "x.xib", document,
      {"--target-device", "iphone", "--minimum-deployment-target", target});
  REQUIRE(result.status == 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  size_t count = 0;
  for (const resources::NibArchive::Object &object : archive.objects)
    for (const resources::NibArchive::Value &value : object.values)
      count += archive.keys[value.key] == key;
  return count;
}

} // unnamed namespace

TEST("a view that a placeholder constraint names does not translate") {
  const std::string root = "<view id=\"r\">" + makeRect() + "<subviews>" +
                           makeSubview("a") + makeSubview("b") +
                           "</subviews>";
  const size_t none = countKeys(makeXib(root + "</view>"), Untranslated);
  CHECK_EQ(countKeys(makeXib(root +
                             makePlaceholder("firstItem=\"a\" "
                                             "firstAttribute=\"top\" "
                                             "secondItem=\"b\" "
                                             "secondAttribute=\"top\"") +
                             "</view>"),
                     Untranslated),
           none + 2);
}

TEST("a cell with only placeholder constraints has constraints") {
  const std::string cell =
      "<collectionViewCell id=\"e\">" + makeRect() +
      "<view key=\"contentView\">" + makeRect() + "</view>";
  const std::string width =
      makePlaceholder("firstAttribute=\"width\"") + "</collectionViewCell>";
  // Before iOS 17 only a content view with constraints is tied to its cell.
  CHECK_EQ(countKeys(makeXib(cell + "</collectionViewCell>"), Untranslated,
                     "13.0"),
           0u);
  CHECK_EQ(countKeys(makeXib(cell + width), Untranslated, "13.0"), 1u);
}

TEST("an empty anonymous content view has no safe area of its own") {
  const std::string cell =
      "<collectionViewCell id=\"e\">" + makeRect() +
      "<view key=\"contentView\">" + makeRect();
  const std::string area =
      "<viewLayoutGuide key=\"safeArea\" id=\"g\"/>";
  const char *const guides = "UIViewLayoutGuides";
  CHECK_EQ(countKeys(makeXib(cell + "</view>" + area +
                             "</collectionViewCell>"),
                     guides),
           0u);
  CHECK_EQ(countKeys(makeXib(cell + "<subviews>" + makeSubview("a") +
                             "</subviews></view>" + area +
                             "</collectionViewCell>"),
                     guides),
           1u);
  // A constraint to it needs it.
  CHECK_EQ(countKeys(makeXib(cell + "</view>" + area +
                             "<constraints><constraint firstItem=\"e\" "
                             "firstAttribute=\"width\" secondItem=\"g\" "
                             "secondAttribute=\"width\" id=\"c\"/>"
                             "</constraints></collectionViewCell>"),
                     guides),
           1u);
}
