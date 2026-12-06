/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


// The XML reader (src/xml/xml.h).

#include <string>

#include "test-framework/test.h"
#include "xml/xml.h"

namespace {

// A compact text of an element: name[a="1"]{children}"text".
std::string dump(const xml::Element &element) {
  std::string out = element.name;

  if (!element.attributes.empty()) {
    out += "[";
    for (size_t i = 0; i < element.attributes.size(); ++i)
      out += (i ? "," : "") + element.attributes[i].first + "=" +
             ut::quoteBytes(element.attributes[i].second);
    out += "]";
  }

  if (!element.children.empty()) {
    out += "{";
    for (size_t i = 0; i < element.children.size(); ++i)
      out += (i ? "," : "") + dump(element.children[i]);
    out += "}";
  }

  if (!element.text.empty())
    out += ut::quoteBytes(element.text);

  return out;
}

std::string parsed(const std::string &text) {
  xml::Element root;
  std::string error;

  if (!xml::parse(text, root, error))
    return "error: " + error;

  return dump(root);
}

} // unnamed namespace

TEST("a workspace as Xcode writes it") {
  CHECK_EQ(parsed("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                  "<Workspace\n"
                  "   version = \"1.0\">\n"
                  "   <FileRef\n"
                  "      location = \"group:App/App.xcodeproj\">\n"
                  "   </FileRef>\n"
                  "</Workspace>\n"),
           "Workspace[version=\"1.0\"]{FileRef[location="
           "\"group:App/App.xcodeproj\"]\"\\x0a   \"}"
           "\"\\x0a   \\x0a\"");
}

TEST("attributes, empty elements and lookups") {
  xml::Element root;
  std::string error;
  REQUIRE(xml::parse("<a x='1' y=\"2\"><b n='1'/><c/><b n='2'></b></a>",
                     root, error));
  CHECK_EQ(root.getAttribute("x"), "1");
  CHECK_EQ(root.getAttribute("z"), "");
  CHECK(root.hasAttribute("y"));
  CHECK(!root.hasAttribute("z"));
  REQUIRE(root.getChild("b"));
  CHECK_EQ(root.getChild("b")->getAttribute("n"), "1");
  CHECK(!root.getChild("d"));
  REQUIRE(root.getChildren("b").size() == 2u);
  CHECK_EQ(root.getChildren("b")[1]->getAttribute("n"), "2");
}

TEST("entities, character references and CDATA") {
  CHECK_EQ(parsed("<a v='&amp;&lt;&gt;&quot;&apos;'>&#65;&#x42;&#xe4;"
                  "<![CDATA[<&>]]></a>"),
           "a[v=\"&<>\\x22'\"]\"AB\\xc3\\xa4<&>\"");
  CHECK_EQ(parsed("<a>&nbsp;</a>"), "error: line 1: unknown entity &nbsp;");
  CHECK_EQ(parsed("<a>&#0;</a>"),
           "error: line 1: invalid character reference &#0;");
  CHECK_EQ(parsed("<a>&#xD800;</a>"),
           "error: line 1: invalid character reference &#xD800;");
  CHECK_EQ(parsed("<a>&#x110000;</a>"),
           "error: line 1: invalid character reference &#x110000;");
  CHECK_EQ(parsed("<a>&amp</a>"), "error: line 1: invalid reference");
}

TEST("line breaks in attribute values become spaces") {
  CHECK_EQ(parsed("<a v='1\n2\t3'/>"), "a[v=\"1 2 3\"]");
  CHECK_EQ(parsed("<a v='1&#10;2'/>"), "a[v=\"1\\x0a2\"]");
}

TEST("comments, processing instructions and DOCTYPE are skipped") {
  CHECK_EQ(parsed("\xEF\xBB\xBF<?xml version='1.0'?><!DOCTYPE a>\n"
                  "<!-- c --><a><!-- <b/> --><?pi x?>t</a><!-- end -->\n"),
           "a\"t\"");
  CHECK_EQ(parsed("<!DOCTYPE a [<!ENTITY x 'y'>]><a/>"),
           "error: line 1: a DOCTYPE with an internal subset is not "
           "supported");
}

TEST("errors name the line") {
  CHECK_EQ(parsed(""), "error: line 1: no root element");
  CHECK_EQ(parsed("<a>\n<b>\n</a>"), "error: line 3: </a> closes <b>");
  CHECK_EQ(parsed("<a>\n<b>"), "error: line 2: unterminated element b");
  CHECK_EQ(parsed("<a/><b/>"), "error: line 1: text after the root element");
  CHECK_EQ(parsed("x<a/>"), "error: line 1: expected an element");
  CHECK_EQ(parsed("<a x=1/>"),
           "error: line 1: expected a quoted attribute value");
  CHECK_EQ(parsed("<a x='1' x='2'/>"),
           "error: line 1: the attribute x is given twice");
  CHECK_EQ(parsed("<a x='1'y='2'/>"),
           "error: line 1: expected '>' or an attribute");
  CHECK_EQ(parsed("<a x/>"), "error: line 1: expected '=' after the "
                             "attribute x");
  CHECK_EQ(parsed("<a x='<'/>"), "error: line 1: '<' in an attribute value");
  CHECK_EQ(parsed("<a><!-- x</a>"), "error: line 1: unterminated comment");
  CHECK_EQ(parsed("<a><![CDATA[x</a>"),
           "error: line 1: unterminated CDATA section");
  CHECK_EQ(parsed("< a/>"), "error: line 1: expected a name");
}

TEST("a failed parse leaves an empty element") {
  xml::Element root;
  std::string error;
  CHECK(!xml::parse("<a><b/>", root, error));
  CHECK_EQ(root.name, "");
  CHECK(root.children.empty());
}

TEST("elements nested up to 256 levels deep") {
  std::string open;
  std::string close;

  for (int i = 0; i < 256; ++i) {
    open += "<a>";
    close += "</a>";
  }

  CHECK_EQ(parsed(open + close).substr(0, 4), "a{a{");
  CHECK_EQ(parsed(open + "<a/>" + close),
           "error: line 1: elements are nested too deeply");
}
