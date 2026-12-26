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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


// The scanner of common/base/xml/scanner.h: the tokens, their offsets and the
// decoding of references. The rules of the tree reader are tested in
// element.cpp.

#include <string>
#include <vector>

#include "common/base/xml/scanner.h"
#include "test-framework/test.h"

namespace {

// One token as text: its kind, offset and content. START_TAG: name, "/" if
// empty, "!" if it has attributes (opaque) and the attributes in brackets.
std::string describe(const xml::Token &token) {
  std::string out = std::to_string(token.offset) + " ";
  const std::string content(token.data, token.size);

  switch (token.kind) {
  case xml::Token::START_TAG:
    out += "START " + content + (token.empty ? "/" : "") +
           (token.hasAttributes ? "!" : "");

    for (const auto &attribute : token.attributes)
      out += "[" + attribute.first + "=" + attribute.second + "]";

    return out;
  case xml::Token::END_TAG:
    return out + "END_TAG " + content;
  case xml::Token::TEXT:
    return out + "TEXT " + ut::quoteBytes(content);
  case xml::Token::REFERENCE:
    return out + "REFERENCE " + ut::quoteBytes(token.decoded);
  case xml::Token::CDATA:
    return out + "CDATA " + ut::quoteBytes(content);
  case xml::Token::COMMENT:
    return out + "COMMENT " + ut::quoteBytes(content);
  case xml::Token::PI:
    return out + "PI " + ut::quoteBytes(content);
  case xml::Token::DOCTYPE:
    return out + "DOCTYPE " + ut::quoteBytes(content);
  case xml::Token::END:
    return out + "END";
  }

  return out;
}

// All tokens up to the end, one per element; a failure ends the list with
// "error <offset>".
std::vector<std::string> scan(const std::string &input,
                              const xml::Settings &settings =
                                  xml::Settings()) {
  xml::Scanner scanner(input.data(), input.size(), settings);
  std::vector<std::string> tokens;
  xml::Token token;

  for (;;) {
    if (!scanner.next(token)) {
      tokens.push_back("error " + std::to_string(scanner.error().offset));
      return tokens;
    }

    tokens.push_back(describe(token));

    if (token.kind == xml::Token::END)
      return tokens;
  }
}

} // unnamed namespace

TEST("tokens of a small document") {
  const std::vector<std::string> expected = {
      "0 PI \"xml version='1.0'\"",
      "21 TEXT \"\\x0a\"",
      "22 DOCTYPE \" a\"",
      "34 START a[x=1][y=2]",
      "49 TEXT \"t\"",
      "50 REFERENCE \"&\"",
      "55 CDATA \"<>\"",
      "69 COMMENT \" c \"",
      "79 START b/",
      "83 END_TAG a",
      "87 END"};
  CHECK_EQ(scan("<?xml version='1.0'?>\n<!DOCTYPE a><a x='1' y=\"2\">t&amp;"
                "<![CDATA[<>]]><!-- c --><b/></a>"),
           expected);
}

TEST("a byte order mark at the start is skipped") {
  const std::vector<std::string> expected = {"3 START a/", "7 END"};
  CHECK_EQ(scan("\xef\xbb\xbf<a/>"), expected);
}

TEST("references are read only inside an element") {
  const std::vector<std::string> outside = {"0 TEXT \"&bogus;\"",
                                            "7 START a/", "11 END"};
  CHECK_EQ(scan("&bogus;<a/>"), outside);
  const std::vector<std::string> inside = {
      "0 START a", "3 TEXT \"x\"", "4 REFERENCE \"&\"", "9 TEXT \"y\"",
      "10 END_TAG a", "14 END"};
  CHECK_EQ(scan("<a>x&amp;y</a>"), inside);
  CHECK_EQ(scan("<a>&bogus;</a>")[1], "error 3");
}

TEST("the text of an element ends at '<' and at '&'") {
  CHECK_EQ(scan("<a>one > two</a>")[1], "3 TEXT \"one > two\"");
  CHECK_EQ(scan("<a>a]]>b</a>")[1], "3 TEXT \"a]]>b\"");
}

TEST("decoded references") {
  CHECK_EQ(scan("<a>&lt;&gt;&amp;&quot;&apos;</a>")[1], "3 REFERENCE \"<\"");
  CHECK_EQ(scan("<a>&#x41;</a>")[1], "3 REFERENCE \"A\"");
  CHECK_EQ(scan("<a>&#65;</a>")[1], "3 REFERENCE \"A\"");
  CHECK_EQ(scan("<a>&#xe9;</a>")[1], "3 REFERENCE \"\\xc3\\xa9\"");
  CHECK_EQ(scan("<a>&#x20AC;</a>")[1], "3 REFERENCE \"\\xe2\\x82\\xac\"");
  CHECK_EQ(scan("<a>&#x1F600;</a>")[1], "3 REFERENCE \"\\xf0\\x9f\\x98\\x80\"");
}

TEST("a failure stays: every later call fails as well") {
  xml::Scanner scanner("<a>&bogus;</a>", 14, xml::Settings());
  xml::Token token;
  REQUIRE(scanner.next(token));
  CHECK(!scanner.next(token));
  CHECK_EQ(scanner.error().code, xml::Error::UNKNOWN_ENTITY);
  CHECK_EQ(scanner.error().detail, "bogus");
  CHECK(!scanner.next(token));
  CHECK_EQ(scanner.error().code, xml::Error::UNKNOWN_ENTITY);
}

TEST("the end of the input gives END again and again") {
  xml::Scanner scanner("<a/>", 4, xml::Settings());
  xml::Token token;
  REQUIRE(scanner.next(token));
  CHECK(scanner.next(token));
  CHECK(token.kind == xml::Token::END);
  CHECK(scanner.next(token));
  CHECK(token.kind == xml::Token::END);
  CHECK_EQ(token.offset, 4u);
}

TEST("unterminated items report the end of the input and their start") {
  const char *const inputs[] = {"<a><!-- x", "<a><?x", "<a><![CDATA[x",
                                "<a><!DOCTYPE x"};
  const xml::Error::Code codes[] = {xml::Error::UNTERMINATED_COMMENT,
                                    xml::Error::UNTERMINATED_PI,
                                    xml::Error::UNTERMINATED_CDATA,
                                    xml::Error::UNTERMINATED_DOCTYPE};

  for (size_t i = 0; i < 4; i++) {
    const std::string input = inputs[i];
    ut::Context context(input);
    xml::Scanner scanner(input.data(), input.size(), xml::Settings());
    xml::Token token;
    REQUIRE(scanner.next(token));
    CHECK(!scanner.next(token));
    CHECK_EQ(scanner.error().code, codes[i]);
    CHECK_EQ(scanner.error().offset, input.size());
    CHECK_EQ(scanner.error().start, 3u);
  }
}

TEST("opaque attributes: whether anything stands in the tag") {
  xml::Settings settings;
  settings.opaqueAttributes = true;
  CHECK_EQ(scan("<a>", settings)[0], "0 START a");
  CHECK_EQ(scan("<a/>", settings)[0], "0 START a/");
  CHECK_EQ(scan("<a />", settings)[0], "0 START a/");
  CHECK_EQ(scan("<a / >", settings)[0], "0 START a/");
  CHECK_EQ(scan("<a x=\"1\">", settings)[0], "0 START a!");
  CHECK_EQ(scan("<a x=\"1\"/>", settings)[0], "0 START a/!");
  CHECK_EQ(scan("<a x='>' y=<>", settings)[0], "0 START a!");
  CHECK_EQ(scan("<a ->", settings)[0], "0 START a!");
  CHECK_EQ(scan("<a \"x\">", settings)[0], "0 START a!");
  CHECK_EQ(scan("<a x='1", settings)[0], "error 7");
  CHECK_EQ(scan("<a x", settings)[0], "error 4");
  xml::Scanner scanner("<a x='1", 7, settings);
  xml::Token token;
  CHECK(!scanner.next(token));
  CHECK_EQ(scanner.error().code, xml::Error::UNTERMINATED_ATTRIBUTE);
  xml::Scanner second("<a x", 4, settings);
  CHECK(!second.next(token));
  CHECK_EQ(second.error().code, xml::Error::UNTERMINATED_START_TAG);
  // Without the setting the attributes are read.
  CHECK_EQ(scan("<a x=\"1\">")[0], "0 START a[x=1]");
}

TEST("tokens have their ends and attribute values their places") {
  const std::string input = "<a x='1&amp;2' yy=\"\">t</a>";
  xml::Scanner scanner(input.data(), input.size(), xml::Settings());
  xml::Token token;
  REQUIRE(scanner.next(token));
  CHECK_EQ(token.end, static_cast<size_t>(21));
  REQUIRE(token.valueSpans.size() == 2);
  CHECK_EQ(input.substr(token.valueSpans[0].begin,
                        token.valueSpans[0].end - token.valueSpans[0].begin),
           std::string("1&amp;2"));
  CHECK_EQ(token.valueSpans[1].begin, token.valueSpans[1].end);
  REQUIRE(scanner.next(token));
  CHECK_EQ(token.end, static_cast<size_t>(22));
  REQUIRE(scanner.next(token));
  CHECK_EQ(token.end, input.size());
}

TEST("declared entities are expanded, also with long names") {
  xml::Settings settings;
  settings.entities["a-long-entity-name"] = "x&y";
  CHECK_EQ(scan("<a>&a-long-entity-name;</a>", settings)[1],
           "3 REFERENCE \"x&y\"");
  CHECK_EQ(scan("<a b='&a-long-entity-name;'/>", settings)[0],
           "0 START a/[b=x&y]");
  CHECK_EQ(scan("<a>&other;</a>", settings)[1], "error 3");
  CHECK_EQ(scan("<a>&a-long-entity-name;</a>")[1], "error 3");
}
