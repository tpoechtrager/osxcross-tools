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

// Size classes in XIBs of iOS: what is refused, and what gives no storage.

#include <string>

#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

std::string makeRect() {
  return "<rect key=\"frame\" x=\"0.0\" y=\"0.0\" width=\"10\" "
         "height=\"10\"/>";
}

// A XIB of a view with a subview "a", the constraints 'constraints' and the
// variations 'variations'.
std::string makeXib(const std::string &constraints,
                    const std::string &variations,
                    const std::string &subview = std::string()) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
         "version=\"3.0\" toolsVersion=\"24128\" "
         "targetRuntime=\"iOS.CocoaTouch\" "
         "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
         "useTraitCollections=\"YES\" useSafeAreas=\"YES\" "
         "colorMatched=\"YES\">\n" IOS_DEPENDENCIES "<objects>"
         "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
         "<placeholder placeholderIdentifier=\"IBFirstResponder\" "
         "id=\"-2\"/><view id=\"root\">"
         "<nil key=\"simulatedDestinationMetrics\"/>" +
         makeRect() +
         "<subviews><view id=\"a\" "
         "translatesAutoresizingMaskIntoConstraints=\"NO\">" +
         makeRect() + subview + "</view></subviews><constraints>" +
         constraints + "</constraints>" + variations +
         "</view></objects>\n</document>\n";
}

std::string makeTop(const std::string &id, const std::string &content = "",
                    const std::string &attributes = "") {
  return "<constraint firstItem=\"a\" firstAttribute=\"top\" "
         "secondItem=\"root\" secondAttribute=\"top\" id=\"" +
         id + "\"" + attributes + ">" + content + "</constraint>";
}

std::string makeMask(const std::string &key, const std::string &entries,
                     const std::string &kind = "constraints") {
  return "<variation key=\"" + key + "\"><mask key=\"" + kind + "\">" +
         entries + "</mask></variation>";
}

harness::Result compileXib(const std::string &document,
                           const char *target = "17.0") {
  return harness::compile("x.xib", document,
                          {"--target-device", "iphone",
                           "--minimum-deployment-target", target});
}

void checkRefused(const std::string &document, const char *message) {
  ut::Context context(document);
  const harness::Result result = compileXib(document);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
  CHECK(result.out.find("Internal error") == std::string::npos);
}

// The number of storages in the NIB.
size_t countStorages(const std::string &document,
                     const char *target = "17.0") {
  ut::Context context(document);
  const harness::Result result = compileXib(document, target);
  REQUIRE(result.status == 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  size_t count = 0;
  for (const resources::NibArchive::Object &object : archive.objects) {
    const std::string &name = archive.classes[object.classIndex].name;
    count += name == "_UIAttributeTraitStorage" ||
             name == "_UIRelationshipTraitStorage";
  }
  return count;
}

const char *const Compact = "heightClass=compact";
const char *const Include = "<include reference=\"c\"/>";

} // unnamed namespace

TEST("keys of variations that are not known to mean something are refused") {
  for (const char *key :
       {"heightClass=compact-heightClass=regular",
        "widthClass=compact-heightClass=compact", "heightClass=any",
        "userInterfaceIdiom=pad", "layoutDirection=leftToRight",
        "heightClass=compact-", "-heightClass=compact", "", "compact"})
    checkRefused(makeXib(makeTop("c"), makeMask(key, Include)), "\"key\"");
  checkRefused(makeXib(makeTop("c"), makeMask(Compact, Include) +
                                         makeMask(Compact, Include)),
               "repeats the key");
}

TEST("masks that name the wrong objects are refused") {
  checkRefused(
      makeXib(makeTop("c"),
              makeMask(Compact, "<exclude reference=\"missing\"/>")),
      "missing");
  // A constraint of another view, and a view that is no subview.
  checkRefused(
      makeXib(makeTop("c"), makeMask(Compact, "<exclude reference=\"a\"/>")),
      "\"reference\"");
  checkRefused(
      makeXib(makeTop("c"),
              makeMask(Compact, "<exclude reference=\"root\"/>", "subviews")),
      "\"reference\"");
  checkRefused(
      makeXib(makeTop("c"),
              makeMask(Compact, std::string(Include) +
                                    "<exclude reference=\"c\"/>")),
      "a second time");
}

TEST("variations without a value that is supported are refused") {
  checkRefused(
      makeXib(makeTop("c"), "<variation key=\"heightClass=compact\"/>"),
      "without a supported value");
  checkRefused(makeXib(makeTop("c"), "<variation key=\"heightClass=compact\" "
                                     "alpha=\"0.5\"/>"),
               "without a supported value");
  checkRefused(
      makeXib(makeTop("c"),
              "<variation key=\"heightClass=compact\"><color "
              "key=\"backgroundColor\" systemColor=\"systemRedColor\"/>"
              "</variation>"),
      "<variation");
  // A value for the default traits.
  checkRefused(makeXib(makeTop("c", "<variation key=\"default\" "
                                    "constant=\"5\"/>"),
                       ""),
               "for the default traits");
  checkRefused(makeXib(makeTop("c",
                               "<variation key=\"heightClass=compact\" "
                               "constant=\"5\"/>",
                               " symbolic=\"YES\""),
                       ""),
               "symbolic");
}

TEST("a mask of subviews needs a mask of the constraints about them") {
  const std::string exclude = "<exclude reference=\"a\"/>";
  checkRefused(makeXib(makeTop("c"),
                       makeMask("default", exclude, "subviews")),
               "mask of subviews");
  const std::string both =
      "<variation key=\"default\"><mask key=\"subviews\">" + exclude +
      "</mask><mask key=\"constraints\"><exclude reference=\"c\"/></mask>"
      "</variation>";
  CHECK_EQ(compileXib(makeXib(makeTop("c"), both)).status, 0);
  // Not with constraints of its own.
  checkRefused(
      makeXib(makeTop("c"), both,
              "<constraints><constraint firstAttribute=\"width\" "
              "constant=\"5\" id=\"w\"/></constraints>"),
      "mask of subviews");
}

TEST("placeholders and masks that name nothing give no storage") {
  const std::string placeholder =
      makeTop("p", "<variation key=\"heightClass=compact\" constant=\"5\"/>",
              " placeholder=\"YES\"");
  CHECK_EQ(countStorages(makeXib(placeholder, "")), 0u);
  CHECK_EQ(countStorages(makeXib(makeTop("c"), makeMask(Compact, ""))), 0u);
  CHECK_EQ(countStorages(makeXib(
               placeholder + makeTop("c"),
               makeMask("default", "<exclude reference=\"p\"/>"))),
           0u);
  CHECK_EQ(countStorages(makeXib(
               placeholder + makeTop("c"),
               makeMask(Compact, "<include reference=\"p\"/>"))),
           1u);
  checkRefused(makeXib(makeTop("p",
                               "<variation key=\"heightClass=compact\" "
                               "axis=\"vertical\"/>",
                               " placeholder=\"YES\""),
                       ""),
               "axis");
}

TEST("a mask entry has to name its object") {
  for (const char *entry : {"<include/>", "<exclude/>"}) {
    checkRefused(makeXib(makeTop("c"), makeMask(Compact, entry)),
                 "without a reference");
    checkRefused(makeXib(makeTop("c"), makeMask("default", entry)),
                 "without a reference");
  }
}

// Apple's ibtool writes nothing for these, on a view and on a placeholder.
TEST("variations of a constraint that set nothing give no storage") {
  const std::string empty = "<variation key=\"heightClass=compact\"/>";
  CHECK_EQ(countStorages(makeXib(makeTop("c", empty), "")), 0u);
  CHECK_EQ(countStorages(makeXib(
               makeTop("p", empty, " placeholder=\"YES\""), "")),
           0u);
  checkRefused(makeXib(makeTop("c", "<variation key=\"heightClass=compact\" "
                                    "priority=\"5\"/>"),
                       ""),
               "priority");
}

TEST("before iOS 17 a spacing of zero in a variation counts as none") {
  const std::string stack =
      "<stackView id=\"s\">" + makeRect() +
      "<variation key=\"heightClass=compact\" spacing=\"0\"/></stackView>";
  const std::string document =
      makeXib("", "", "<subviews>" + stack + "</subviews>");
  CHECK_EQ(countStorages(document), 1u);
  CHECK_EQ(countStorages(document, "16.4"), 0u);
}

TEST("size classes in a storyboard are refused") {
  const std::string storyboard = harness::change(
      harness::readData("launch/safearea.storyboard"), "</imageView>",
      "<variation key=\"widthClass=regular\" hidden=\"YES\"/></imageView>");
  const harness::Result result =
      harness::compile("x.storyboard", storyboard,
                       {"--target-device", "iphone",
                        "--minimum-deployment-target", "17.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "in a storyboard is not supported");
}
