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

#include "document/design-names.h"
#include "document/reader.h"
#include "target/class-names.h"
#include "test-framework/test.h"

namespace {

document::Problems parse(const std::string &text) {
  document::Problems problems;
  document::Document document;
  document.parse(util::toBytes(text), problems);
  return problems;
}

} // unnamed namespace

TEST("documents that cannot be read") {
  const char *const documents[] = {
      "<a><b></a>",
      "<!DOCTYPE a [<!ENTITY x \"y\">]><a/>",
      "<a>text</a>",
      "<a x=\"&#1;\"/>",
      "<a>\x01</a>",
      "<a x=\"\xff\"/>",
      "<a><b id=\"1\"/><c id=\"1\"/></a>",
  };
  for (const char *text : documents) {
    ut::Context context(text);
    CHECK(!parse(text).empty());
  }
  CHECK(parse("<a>\r\n <string>a\r\nb</string></a>").empty());
}

TEST("stray text is only accepted in the items of a menu of macOS") {
  const std::string mac = "<document targetRuntime=\"MacOSX.Cocoa\">";
  const std::string ios = "<document targetRuntime=\"iOS.CocoaTouch\">";
  CHECK(parse(mac + "<menu><items>+<menuItem/>a &amp; b</items></menu>"
                    "</document>")
            .empty());
  const std::string documents[] = {
      ios + "<menu><items>+<menuItem/></items></menu></document>",
      mac + "<menu>+<items/></menu></document>",
      mac + "<menu><items><menuItem>+</menuItem></items></menu></document>",
      mac + "<toolbar><items>+</items></toolbar></document>",
      mac + "<subviews>+</subviews></document>",
  };
  for (const std::string &text : documents) {
    ut::Context context(text);
    CHECK(!parse(text).empty());
  }
}

TEST("what nobody read is reported") {
  document::Problems problems;
  document::Document document;
  REQUIRE(document.parse(
      util::toBytes("<scene used=\"1\" unused=\"2\" userLabel=\"x\">"
                    "<point key=\"canvasLocation\" x=\"1\"/>"
                    "<b><c/></b><string key=\"k\">t</string></scene>"),
      problems));
  document::Reader reader(document.getRoot(), problems);
  CHECK_EQ(reader.integer("used", 0), 1);
  document::Reader string(*reader.child("string", "k"), problems);
  document.reportUnread(problems);
  REQUIRE(problems.get().size() == 3);
  CHECK_CONTAINS(problems.get()[0].message, "\"unused\"");
  CHECK_CONTAINS(problems.get()[1].message, "<b>");
  CHECK_CONTAINS(problems.get()[2].message, "text of <string key=\"k\">");
}

TEST("values that are not of their type") {
  document::Problems problems;
  document::Document document;
  REQUIRE(document.parse(
      util::toBytes("<a f=\"yes\" i=\"1x\" c=\"z\" r=\"none\"/>"), problems));
  document::Reader reader(document.getRoot(), problems);
  reader.flag("f", false);
  reader.integer("i", 0);
  const document::Choice choices[] = {{"y", 1}, {nullptr, 0}};
  reader.choice("c", choices, 0);
  CHECK(!reader.reference("r"));
  CHECK_EQ(problems.get().size(), 4u);
}

TEST("names of custom classes") {
  target::Target target;
  target.module = "My App";
  // The lengths count bytes (report/2026-12-30, "Names of custom classes").
  CHECK_EQ(target::getCustomClass("Foo", "", true, target).name,
           "_TtC6My App3Foo");
  CHECK_EQ(target::getCustomClass("Foo", "Other", false, target).name,
           "_TtC5Other3Foo");
  target.module.clear();
  CHECK_EQ(target::getCustomClass("Foo", "", true, target).name, "Foo");
}

TEST("only UTF-8 may be declared") {
  for (const char *encoding : {"UTF-8", "utf-8"})
    CHECK(parse(std::string("<?xml version=\"1.0\" encoding=\"") + encoding +
                "\"?><a/>")
              .empty());
  CHECK(!parse("<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a/>").empty());
  CHECK(!parse("\xEF\xBB\xBF<?xml encoding='UTF-16' version='1.0'?><a/>")
             .empty());
}

TEST("ids that Apple's tool orders like we do") {
  const auto accepted = [](const char *id) {
    return parse("<a id=\"" + std::string(id) + "\"/>").empty();
  };
  for (const char *id :
       {"-1", "-2", "-3", "0", "7", "123456789012345678", "07a", "Kt2-x1",
        "0x1"})
    CHECK(accepted(id));
  for (const char *id : {"-4", "-a", "007", "00", "1234567890123456789",
                         "a.b", "+1", "a b"})
    CHECK(!accepted(id));
  CHECK(parse("<device id=\"retina6_1\"/>").empty());
}
