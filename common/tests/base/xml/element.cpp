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


// The tree reader (common/base/xml/element.h) with its default settings: what
// it accepts and refuses, and what it reports. Each row is a document and the
// tree it gives, or "error: <code> <offset>" (and "(start N)" where the item
// that went wrong starts elsewhere). The tests pin the behavior as it is,
// including the places where it differs from the XML specification; the
// comments name those places. The rules that the settings change are tested
// further down.

#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/xml-dump.h"
#include "test-framework/test.h"

namespace {

struct Row {
  std::string input;
  std::string expected;
};

const char *codeName(xml::Error::Code code) {
  switch (code) {
  case xml::Error::NONE:
    return "NONE";
  case xml::Error::NAME_EXPECTED:
    return "NAME_EXPECTED";
  case xml::Error::UNTERMINATED_START_TAG:
    return "UNTERMINATED_START_TAG";
  case xml::Error::SLASH_NOT_GT:
    return "SLASH_NOT_GT";
  case xml::Error::SPACE_EXPECTED:
    return "SPACE_EXPECTED";
  case xml::Error::EQUALS_EXPECTED:
    return "EQUALS_EXPECTED";
  case xml::Error::QUOTE_EXPECTED:
    return "QUOTE_EXPECTED";
  case xml::Error::UNTERMINATED_ATTRIBUTE:
    return "UNTERMINATED_ATTRIBUTE";
  case xml::Error::LT_IN_ATTRIBUTE:
    return "LT_IN_ATTRIBUTE";
  case xml::Error::DUPLICATE_ATTRIBUTE:
    return "DUPLICATE_ATTRIBUTE";
  case xml::Error::END_TAG_NOT_CLOSED:
    return "END_TAG_NOT_CLOSED";
  case xml::Error::UNTERMINATED_COMMENT:
    return "UNTERMINATED_COMMENT";
  case xml::Error::UNTERMINATED_PI:
    return "UNTERMINATED_PI";
  case xml::Error::UNTERMINATED_CDATA:
    return "UNTERMINATED_CDATA";
  case xml::Error::UNTERMINATED_DOCTYPE:
    return "UNTERMINATED_DOCTYPE";
  case xml::Error::INTERNAL_SUBSET:
    return "INTERNAL_SUBSET";
  case xml::Error::UNTERMINATED_REFERENCE:
    return "UNTERMINATED_REFERENCE";
  case xml::Error::UNKNOWN_ENTITY:
    return "UNKNOWN_ENTITY";
  case xml::Error::INVALID_CHAR_REFERENCE:
    return "INVALID_CHAR_REFERENCE";
  case xml::Error::TOO_DEEP:
    return "TOO_DEEP";
  case xml::Error::TOO_MANY_ELEMENTS:
    return "TOO_MANY_ELEMENTS";
  case xml::Error::MISMATCHED_END_TAG:
    return "MISMATCHED_END_TAG";
  case xml::Error::UNTERMINATED_ELEMENT:
    return "UNTERMINATED_ELEMENT";
  case xml::Error::NO_ROOT_ELEMENT:
    return "NO_ROOT_ELEMENT";
  case xml::Error::EXPECTED_ELEMENT:
    return "EXPECTED_ELEMENT";
  case xml::Error::DATA_AFTER_ROOT:
    return "DATA_AFTER_ROOT";
  }

  return "?";
}

std::string describe(const xml::Error &error) {
  std::string text = std::string(codeName(error.code)) + " " +
                     std::to_string(error.offset);

  if (error.start != error.offset)
    text += " (start " + std::to_string(error.start) + ")";

  return text;
}

std::string show(const std::string &input,
                 const xml::Settings &settings = xml::Settings()) {
  xml::Element root;
  xml::Error error;

  if (!xml::parse(input.data(), input.size(), settings, root, error))
    return "error: " + describe(error);

  return harness::dumpXml(root);
}

void checkRows(const std::vector<Row> &rows,
               const xml::Settings &settings = xml::Settings()) {
  for (const Row &row : rows) {
    ut::Context context(ut::quoteBytes(row.input));
    CHECK_EQ(show(row.input, settings), row.expected);
  }
}

std::string escape(const std::string &text) {
  std::string out;

  for (char c : text) {
    if (c == '\n')
      out += "\\n";
    else if (c == '\t')
      out += "\\t";
    else
      out += c;
  }

  return out;
}

// The format of fixtures/xml.py: name, attributes, the text of the element
// (its own character data) trimmed, one line for each element.
void dumpFixture(const xml::Element &node, unsigned depth, std::string &out) {
  out += std::string(depth * 2, ' ') + node.name;

  for (const auto &attribute : node.attributes)
    out += " " + attribute.first + "=\"" + escape(attribute.second) + "\"";

  std::string text = escape(node.trimmedText());

  if (!text.empty())
    out += ": " + text;

  out += "\n";

  for (const xml::Element &child : node.children)
    dumpFixture(child, depth + 1, out);
}

std::string nested(size_t depth) {
  std::string text;

  for (size_t i = 0; i < depth; ++i)
    text += "<a>";

  for (size_t i = 0; i < depth; ++i)
    text += "</a>";

  return text;
}

} // unnamed namespace

TEST("names start with a letter, '_', ':' or a byte from 0x80") {
  checkRows({
    {"<_a/>", "_a"},
    {"<:a/>", ":a"},
    {"<a1-.:_/>", "a1-.:_"},
    {"<A/>", "A"},
    {"<\xc3\xa9/>", "\\xc3\\xa9"},
    {"<a \xc3\xa9=\"1\"/>", "a[\\xc3\\xa9=1]"},
    {"<a b:c=\"1\"/>", "a[b:c=1]"},
    {"<a:b></a:b>", "a:b"},
    // XML does not allow a digit, '-' or '.' at the start of a name; this
    // reader refuses it in element names, attribute names and end tags.
    {"<1a/>", "error: NAME_EXPECTED 1"},
    {"<-a/>", "error: NAME_EXPECTED 1"},
    {"<.a/>", "error: NAME_EXPECTED 1"},
    {"<a 1x=\"v\"/>", "error: NAME_EXPECTED 3"},
    {"<a -x=\"v\"/>", "error: NAME_EXPECTED 3"},
    {"<a><1b/></a>", "error: NAME_EXPECTED 4"},
    {"<a></1a></a>", "error: NAME_EXPECTED 5"},
    {"<a>< b/></a>", "error: NAME_EXPECTED 4"},
    {"</a>", "error: NAME_EXPECTED 1"},
    {"<a></A>", "error: MISMATCHED_END_TAG 6"},
  });
}

TEST("elements nested up to 64 levels are read") {
  CHECK_EQ(show(nested(64)).substr(0, 8), "a{a{a{a{");
  CHECK_EQ(show(nested(65)), "error: TOO_DEEP 192");
  // The depth counts elements, not the text or the comments between them.
  CHECK_EQ(show(nested(65) + "<!-- x -->"),
           "error: TOO_DEEP 192");
  CHECK_EQ(show("<r>" + nested(63) + "</r>").substr(0, 8), "r{a{a{a{");
  CHECK_EQ(show("<r>" + nested(64) + "</r>"),
           "error: TOO_DEEP 192");
}

TEST("the number of elements is limited, the root counts") {
  const std::string text = "<a><b/><b><c/></b></a>";
  xml::Settings settings;
  settings.maxElements = 4;
  CHECK_EQ(show(text, settings), "a{b,b{c}}");
  settings.maxElements = 3;
  CHECK_EQ(show(text, settings), "error: TOO_MANY_ELEMENTS 10");
  settings.maxElements = 1;
  CHECK_EQ(show("<a/>", settings), "a");
  // Attributes, text and comments are not elements.
  CHECK_EQ(show("<a x='1'>t<!-- c --><![CDATA[x]]></a>", settings),
           "a[x=1]\"tx\"");
  // No limit by default and with 0.
  settings.maxElements = 0;
  CHECK_EQ(show(text, settings), "a{b,b{c}}");
  CHECK_EQ(show(text), "a{b,b{c}}");
}

TEST("the document: BOM, misc items, one root element") {
  checkRows({
    {"<a/>", "a"},
    {"<a/>\n", "a"},
    {"\n\t <a/> \n", "a"},
    {"\xef\xbb\xbf<a/>", "a"},
    {"<?xml version=\"1.0\"?><a/>", "a"},
    {"<?xml version=\"1.0\"?>\n<?pi x?><!-- c --><a/><?pi y?><!-- d -->\n",
     "a"},
    {"<!DOCTYPE a><!-- c --><?pi?>\n<a/>", "a"},
    {"", "error: NO_ROOT_ELEMENT 0"},
    {"\n", "error: NO_ROOT_ELEMENT 1"},
    {"<?xml?>", "error: NO_ROOT_ELEMENT 7"},
    {"text<a/>", "error: EXPECTED_ELEMENT 0"},
    {"x", "error: EXPECTED_ELEMENT 0"},
    {"<", "error: NAME_EXPECTED 1"},
    {"<a/><b/>", "error: DATA_AFTER_ROOT 4"},
    {"<a></a><a></a>", "error: DATA_AFTER_ROOT 7"},
    {"<a/>text", "error: DATA_AFTER_ROOT 4"},
    {"<a/>x", "error: DATA_AFTER_ROOT 4"},
    // The byte order mark is skipped once, and only at the start.
    {"\xef\xbb\xbf\xef\xbb\xbf<a/>", "error: EXPECTED_ELEMENT 3"},
    {" \xef\xbb\xbf<a/>", "error: EXPECTED_ELEMENT 1"},
    {"<a/>\xef\xbb\xbf", "error: DATA_AFTER_ROOT 4"},
    {"<a>\xef\xbb\xbf</a>", "a\"\\xef\\xbb\\xbf\""},
    {"<a/><![CDATA[x]]>", "error: DATA_AFTER_ROOT 4"},
    // A tag after the root is refused at its '<', whatever follows.
    {"<a/><", "error: DATA_AFTER_ROOT 4"},
    {"<a/></", "error: DATA_AFTER_ROOT 4"},
    {"<a/></b>", "error: DATA_AFTER_ROOT 4"},
    {"<a/><!x", "error: DATA_AFTER_ROOT 4"},
    {"<a/><1", "error: DATA_AFTER_ROOT 4"},
    {"<a></a><", "error: DATA_AFTER_ROOT 7"},
    {"<a/> <b x=1/>", "error: DATA_AFTER_ROOT 5"},
    {"<![CDATA[x]]><a/>", "error: NAME_EXPECTED 1"},
  });
}

TEST("comments and processing instructions") {
  checkRows({
    {"<!-- c --><a/>", "a"},
    {"<!----><a/>", "a"},
    {"<!-- -- --><a/>", "a"},
    {"<a><!-- c --></a>", "a"},
    {"<a><!-- x --><b/></a>", "a{b}"},
    {"<a><?x?></a>", "a"},
    {"<a><?x ?>t</a>", "a\"t\""},
    {"<a>t<?x?>u</a>", "a\"tu\""},
    {"<a/><!-- x --> <?y?> \n", "a"},
    // The end of a comment or an instruction is searched after its start,
    // so "<!-->" and "<?>" are not complete.
    {"<!--><a/>", "error: UNTERMINATED_COMMENT 9 (start 0)"},
    {"<!---><a/>", "error: UNTERMINATED_COMMENT 10 (start 0)"},
    {"<a><!--></a>", "error: UNTERMINATED_COMMENT 12 (start 3)"},
    {"<a><!---></a>", "error: UNTERMINATED_COMMENT 13 (start 3)"},
    {"<?>", "error: UNTERMINATED_PI 3 (start 0)"},
    {"<?>\n<a/>", "error: UNTERMINATED_PI 8 (start 0)"},
    {"<a><?></a>", "error: UNTERMINATED_PI 10 (start 3)"},
    // The offset of an unterminated item is the end of the input.
    {"<!-- unterminated <a/>", "error: UNTERMINATED_COMMENT 22 (start 0)"},
    {"<?xml version=\"1.0\"",
     "error: UNTERMINATED_PI 19 (start 0)"},
    {"<a/><?pi", "error: UNTERMINATED_PI 8 (start 4)"},
  });
}

TEST("DOCTYPE only before the root element, the internal subset is skipped") {
  checkRows({
    {"<!DOCTYPE a><a/>", "a"},
    {"<!DOCTYPE a>\n<a/>", "a"},
    {"<!DOCTYPE a SYSTEM \"a.dtd\"><a/>", "a"},
    {"<!DOCTYPE a ><a/>", "a"},
    {"<?xml?><!DOCTYPE a><a/>", "a"},
    {"<!-- c --><!DOCTYPE a><a/>", "a"},
    // Quoted strings may hold '>' and brackets.
    {"<!DOCTYPE a SYSTEM \"a>b\"><a/>", "a"},
    {"<!DOCTYPE a SYSTEM 'a>b'><a/>", "a"},
    {"<!DOCTYPE a [ \"]\" ]><a/>", "a"},
    {"<!DOCTYPE a [ '>' ]><a/>", "a"},
    {"<!DOCTYPE a [ <!ENTITY e \"x]y\"> ]><a/>", "a"},
    // The brackets nest. The text between them is not read.
    {"<!DOCTYPE a [ ]><a/>", "a"},
    {"<!DOCTYPE a [ ] ><a/>", "a"},
    {"<!DOCTYPE a [<!ENTITY x \"y\">]><a/>", "a"},
    {"<!DOCTYPE a [ <![INCLUDE[ x ]]> ]><a/>", "a"},
    {"<!DOCTYPE a [ [ ] ]><a/>", "a"},
    // The declarations of the subset are not read: an entity stays unknown.
    {"<!DOCTYPE a [<!ENTITY x \"y\">]><a>&x;</a>",
     "error: UNKNOWN_ENTITY 33"},
    // Only the "DOCTYPE" in capitals starts a declaration, and only one.
    // XML needs a space and a name after it; this reader does not.
    {"<!DOCTYPE><a/>", "a"},
    {"<!DOCTYPEa><a/>", "a"},
    {"<!doctype a><a/>", "error: NAME_EXPECTED 1"},
    {"<!DOCTYPE a><!DOCTYPE b><a/>", "error: NAME_EXPECTED 13"},
    {"<a/><!DOCTYPE a>", "error: DATA_AFTER_ROOT 4"},
    {"<a><!DOCTYPE a></a>", "error: NAME_EXPECTED 4"},
    {"<a><!DOCTYPE a>t</a>", "error: NAME_EXPECTED 4"},
    {"<a/><!DOCTYPE a [x]>", "error: DATA_AFTER_ROOT 4"},
    // An unterminated one reports the end of the input.
    {"<!DOCTYPE", "error: UNTERMINATED_DOCTYPE 9 (start 0)"},
    {"<!DOCTYPE a [ ><a/>", "error: UNTERMINATED_DOCTYPE 19 (start 0)"},
    {"<!DOCTYPE a [ \"><a/>", "error: UNTERMINATED_DOCTYPE 20 (start 0)"},
    {"<!DOCTYPE a \"><a/>", "error: UNTERMINATED_DOCTYPE 18 (start 0)"},
    {"<!DOCTYPE a [ ]", "error: UNTERMINATED_DOCTYPE 15 (start 0)"},
    {"<!DOCTYPE a [ ]>", "error: NO_ROOT_ELEMENT 16"},
  });
}

TEST("attributes: values, quotes, white space, duplicates") {
  checkRows({
    {"<a x=\"\"/>", "a[x=]"},
    {"<a x=\"1\" y='2'/>", "a[x=1][y=2]"},
    {"<a y=\"1\" x=\"2\"/>", "a[y=1][x=2]"},
    {"<a x = \"1\"/>", "a[x=1]"},
    {"<a x=\"1\" />", "a[x=1]"},
    {"<a   x=\"1\"   >t</a   >", "a[x=1]\"t\""},
    {"<a\n x=\"1\"\n>t</a\n>", "a[x=1]\"t\""},
    {"<a x='a\"b'/>", "a[x=a\"b]"},
    {"<a x=\"a'b\"/>", "a[x=a'b]"},
    {"<a x='>'/>", "a[x=>]"},
    {"<a x=\"&amp;&lt;&gt;&quot;&apos;\"/>", "a[x=&<>\"']"},
    {"<a x=\"&#x41;&#66;\"/>", "a[x=AB]"},
    // Each tab, CR and LF in a value becomes one space (CR LF two), the
    // references to them do not.
    {"<a x=\"1\n2\t3\r4  5\"/>", "a[x=1 2 3 4  5]"},
    {"<a x=\"\r\n\"/>", "a[x=  ]"},
    {"<a x=\"&#10;&#9;&#13;\"/>", "a[x=\\n\\t\\r]"},
    {"<a x=\"1\" x=\"2\"/>", "error: DUPLICATE_ATTRIBUTE 14"},
    {"<a x=\"1\"y=\"2\"/>",
     "error: SPACE_EXPECTED 8"},
    {"<a x/>", "error: EQUALS_EXPECTED 4"},
    {"<a x=1/>", "error: QUOTE_EXPECTED 5"},
    {"<a x=/>", "error: QUOTE_EXPECTED 5"},
    {"<a x='<'/>", "error: LT_IN_ATTRIBUTE 6"},
    {"<a x=\"<![CDATA[x]]>\"/>",
     "error: LT_IN_ATTRIBUTE 6"},
    {"<a x=\"&bogus;\"/>", "error: UNKNOWN_ENTITY 6"},
    {"<a x=\"a", "error: UNTERMINATED_ATTRIBUTE 7"},
    {"<a x='1", "error: UNTERMINATED_ATTRIBUTE 7"},
    {"<a x='", "error: UNTERMINATED_ATTRIBUTE 6"},
    {"<a /x/>", "error: SLASH_NOT_GT 3"},
    {"<a / >", "error: SLASH_NOT_GT 3"},
    {"<a/ >", "error: SLASH_NOT_GT 2"},
    {"<a", "error: UNTERMINATED_START_TAG 2"},
    {"<a x='1'", "error: UNTERMINATED_START_TAG 8"},
  });
}

TEST("predefined entities") {
  checkRows({
    {"<a>&amp;&lt;&gt;&quot;&apos;</a>", "a\"&<>\"'\""},
    {"<a>&amp;amp;</a>", "a\"&amp;\""},
    {"<a>&lt;b/&gt;</a>", "a\"<b/>\""},
    {"<a>&bogus;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&AMP;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&Amp;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&#;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&amp x;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&amp</a>", "error: UNTERMINATED_REFERENCE 3"},
    {"<a>x &amp</a>", "error: UNTERMINATED_REFERENCE 5"},
    // A reference of up to 12 characters between '&' and ';' is looked at.
    {"<a>&abcdefghijk;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&abcdefghijkl;</a>", "error: UNKNOWN_ENTITY 3"},
    {"<a>&abcdefghijklm;</a>", "error: UNTERMINATED_REFERENCE 3"},
  });
}

TEST("character references") {
  checkRows({
    {"<a>&#65;&#x41;&#x4a;&#x4A;</a>", "a\"AAJJ\""},
    {"<a>&#1;&#x1f;</a>", "a\"\\x01\\x1f\""},
    // The UTF-8 forms of 1 to 4 bytes.
    {"<a>&#x7f;&#x80;&#x7ff;&#x800;&#xfffd;&#x10000;&#x10FFFF;</a>",
     "a\"\\x7f\\xc2\\x80\\xdf\\xbf\\xe0\\xa0\\x80\\xef\\xbf\\xbd"
     "\\xf0\\x90\\x80\\x80\\xf4\\x8f\\xbf\\xbf\""},
    {"<a>&#1114111;</a>", "a\"\\xf4\\x8f\\xbf\\xbf\""},
    {"<a>&#xD7FF;&#xE000;</a>", "a\"\\xed\\x9f\\xbf\\xee\\x80\\x80\""},
    // NUL, the surrogates, U+FFFE and U+FFFF, and what is above U+10FFFF.
    {"<a>&#0;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x0;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#xD800;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#xDFFF;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#xFFFE;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#xFFFF;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x110000;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#1114112;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#12345678;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    // Only digits, a lower case 'x' and hexadecimal digits are allowed.
    {"<a>&#x;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#X41;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#-65;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#+65;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&# 65;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#\t65;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#65 ;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x0x41;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x0X41;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x+41;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#xg;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#6a;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x41g;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    // Leading zeros are digits: up to 12 characters after '&' in all.
    {"<a>&#0000000065;</a>", "a\"A\""},
    {"<a>&#x00000041;</a>", "a\"A\""},
    {"<a>&#x000000041;</a>", "a\"A\""},
    {"<a>&#x0000000041;</a>", "a\"A\""},
    {"<a>&#x00000000041;</a>", "error: UNTERMINATED_REFERENCE 3"},
  });
}

TEST("CDATA sections and text") {
  checkRows({
    {"<a><![CDATA[x]]></a>", "a\"x\""},
    {"<a><![CDATA[<&>]]></a>", "a\"<&>\""},
    {"<a><![CDATA[]]></a>", "a"},
    {"<a><![CDATA[x]]]]></a>", "a\"x]]\""},
    {"<a>t<![CDATA[x]]>u</a>", "a\"txu\""},
    {"<a><![CDATA[a]]><![CDATA[b]]></a>", "a\"ab\""},
    {"<a><![CDATA[ ]]> </a>", "a\"  \""},
    {"<a><![CDATA[&amp;]]></a>", "a\"&amp;\""},
    {"<a><![CDATA[\r\n]]></a>", "a\"\\r\\n\""},
    {"<a><![CDATA[\xc3]]></a>", "a\"\\xc3\""},
    // "]]>" and ">" in text are not errors, as XML wants for "]]>".
    {"<a>]]></a>", "a\"]]>\""},
    {"<a>x]]>y</a>", "a\"x]]>y\""},
    {"<a>a>b</a>", "a\"a>b\""},
    {"<a><![cdata[x]]></a>", "error: NAME_EXPECTED 4"},
    {"<a><![CDATA[x</a>", "error: UNTERMINATED_CDATA 17 (start 3)"},
    {"<a><![CDATA[x]]</a>", "error: UNTERMINATED_CDATA 19 (start 3)"},
    {"<a>><</a>", "error: NAME_EXPECTED 5"},
  });
}

TEST("mixed content: the text of an element is its own, in one string") {
  checkRows({
    {"<a>one<b/>two<c>x</c>three</a>", "a{b,c\"x\"}\"onetwothree\""},
    {"<a> <b/> <b/> </a>", "a{b,b}\"   \""},
    {"<a><b>1</b><c>2</c><b>3</b></a>", "a{b\"1\",c\"2\",b\"3\"}"},
    {"<a>one<b/>t&amp;wo<![CDATA[<3>]]></a>", "a{b}\"onet&wo<3>\""},
    // Line ends are kept as they are.
    {"<a>\r\n\r</a>", "a\"\\r\\n\\r\""},
    {"<a>  \n  </a>", "a\"  \\n  \""},
  });
}

TEST("bytes that are not UTF-8 or not XML characters are taken as they are") {
  checkRows({
    {"<a>\xff</a>", "a\"\\xff\""},
    {"<a>\xc3</a>", "a\"\\xc3\""},
    {"<a>\x80</a>", "a\"\\x80\""},
    {"<a>\xc0\x80</a>", "a\"\\xc0\\x80\""},
    {"<a>\xed\xa0\x80</a>", "a\"\\xed\\xa0\\x80\""},
    {"<a>\xf5\x80\x80\x80</a>", "a\"\\xf5\\x80\\x80\\x80\""},
    {"<a>\xef\xbf\xbe\xef\xbf\xbf</a>", "a\"\\xef\\xbf\\xbe\\xef\\xbf\\xbf\""},
    {"<a x=\"\xff\"/>", "a[x=\\xff]"},
    {"<\xff/>", "\\xff"},
    {"<a \xff=\"1\"/>", "a[\\xff=1]"},
    {"<a>\x01\x02</a>", "a\"\\x01\\x02\""},
  });
  CHECK_EQ(show(std::string("<a>\0</a>", 8)), "a\"\\x00\"");
  CHECK_EQ(show(std::string("<a x=\"\0\"/>", 10)), "a[x=\\x00]");
  CHECK_EQ(show(std::string("<a/>\0", 5)),
           "error: DATA_AFTER_ROOT 4");
  CHECK_EQ(show(std::string("<a\0/>", 5)),
           "error: SPACE_EXPECTED 2");
}

TEST("errors: message and byte offset") {
  checkRows({
    {"<a>", "error: UNTERMINATED_ELEMENT 3"},
    {"<a><b>", "error: UNTERMINATED_ELEMENT 6"},
    {"<a>text", "error: UNTERMINATED_ELEMENT 7"},
    {"<a><b></a>", "error: MISMATCHED_END_TAG 9"},
    {"<a></b>", "error: MISMATCHED_END_TAG 6"},
    {"<a>t</a x>", "error: END_TAG_NOT_CLOSED 8"},
    {"<a x", "error: EQUALS_EXPECTED 4"},
    {"<a/>text", "error: DATA_AFTER_ROOT 4"},
  });
  // Only the first problem is kept.
  CHECK_EQ(show("<a>&bogus;&#0;"), "error: UNKNOWN_ENTITY 3");
}

TEST("maxDepth sets the nesting that is read") {
  xml::Settings settings;
  settings.maxDepth = 256;
  CHECK_EQ(show(nested(256), settings).substr(0, 8), "a{a{a{a{");
  CHECK_EQ(show(nested(257), settings), "error: TOO_DEEP 768");
  settings.maxDepth = 1;
  CHECK_EQ(show("<a/>", settings), "a");
  CHECK_EQ(show("<a><b/></a>", settings), "error: TOO_DEEP 3");
  // The depth is checked at the '<', before the name and the attributes.
  CHECK_EQ(show("<a><b x=1/></a>", settings), "error: TOO_DEEP 3");
  CHECK_EQ(show("<a><", settings), "error: TOO_DEEP 3");
  CHECK_EQ(show("<a><1", settings), "error: TOO_DEEP 3");
}

TEST("maxElements is checked before the name and the attributes") {
  xml::Settings settings;
  settings.maxElements = 1;
  CHECK_EQ(show("<a><b x=1/></a>", settings), "error: TOO_MANY_ELEMENTS 3");
  CHECK_EQ(show("<a><", settings), "error: TOO_MANY_ELEMENTS 3");
  CHECK_EQ(show("<a><1", settings), "error: TOO_MANY_ELEMENTS 3");
}

TEST("a tag with many attributes: duplicates are found, the cost is not "
     "quadratic") {
  const size_t count = 100000;
  std::string many;

  for (size_t i = 0; i < count; ++i)
    many += " n" + std::to_string(i) + "=\"\"";

  xml::Element root;
  xml::Error error;
  const std::string text = "<a" + many + "/>";
  REQUIRE(xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(root.attributes.size(), count);
  CHECK_EQ(root.attributes[count - 1].first, "n99999");

  // The duplicate of an attribute early, in the middle and last in the list
  // is reported where its value ends, as for a few attributes.
  for (size_t index : {size_t(0), size_t(15), size_t(16), count / 2,
                       count - 1}) {
    ut::Context context(std::to_string(index));
    const std::string dup = " n" + std::to_string(index) + "=\"\"";
    const std::string both = "<a" + many + dup + "/>";
    CHECK_EQ(show(both),
             "error: DUPLICATE_ATTRIBUTE " +
                 std::to_string(2 + many.size() + dup.size()));
  }

  // Around the number up to which names are compared one by one.
  for (size_t n : {size_t(15), size_t(16), size_t(17)}) {
    std::string few;

    for (size_t i = 0; i < n; ++i)
      few += " k" + std::to_string(i) + "=\"\"";

    ut::Context context(std::to_string(n));
    CHECK(show("<a" + few + "/>").find("error") == std::string::npos);

    for (size_t i = 0; i < n; ++i) {
      const std::string dup = " k" + std::to_string(i) + "=\"\"";
      CHECK_EQ(show("<a" + few + dup + "/>"),
               "error: DUPLICATE_ATTRIBUTE " +
                   std::to_string(2 + few.size() + dup.size()));
    }
  }
}

TEST("settings: the DOCTYPE may stand anywhere") {
  xml::Settings settings;
  settings.doctype = xml::Settings::ANYWHERE;
  checkRows({
    {"<!DOCTYPE a><a/>", "a"},
    {"<!DOCTYPE a><!DOCTYPE b><a/>", "a"},
    {"<a/><!DOCTYPE a>", "a"},
    {"<a><!DOCTYPE a></a>", "a"},
    {"<a><!DOCTYPE a>t</a>", "a\"t\""},
    {"<!doctype a><a/>", "error: NAME_EXPECTED 1"},
    {"<a/><!DOCTYPE a [x]>", "a"},
  }, settings);
}

TEST("settings: the internal subset of a DOCTYPE is refused") {
  xml::Settings settings;
  settings.internalSubset = xml::Settings::REFUSE;
  checkRows({
    {"<!DOCTYPE a><a/>", "a"},
    {"<!DOCTYPE a SYSTEM \"[\"><a/>", "a"},
    {"<!DOCTYPE a SYSTEM \"a>b\"><a/>", "a"},
    {"<!DOCTYPE a [ ]><a/>", "error: INTERNAL_SUBSET 0"},
    {"<!DOCTYPE a [<!ENTITY x \"y\">]><a/>", "error: INTERNAL_SUBSET 0"},
    {"<!DOCTYPE a [ ><a/>", "error: INTERNAL_SUBSET 0"},
    {"<!-- c -->\n<!DOCTYPE a [ ]><a/>", "error: INTERNAL_SUBSET 11"},
    {"<!DOCTYPE a \"><a/>", "error: UNTERMINATED_DOCTYPE 18 (start 0)"},
  }, settings);
}

TEST("settings: references to characters have at most maxReferenceDigits "
     "digits") {
  xml::Settings settings;
  settings.maxReferenceDigits = 8;
  checkRows({
    {"<a>&#00000065;&#x00000041;</a>", "a\"AA\""},
    {"<a>&#000000065;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a>&#x000000041;</a>", "error: INVALID_CHAR_REFERENCE 3"},
    {"<a x=\"&#x000000041;\"/>", "error: INVALID_CHAR_REFERENCE 6"},
    {"<a>&#x41;</a>", "a\"A\""},
  }, settings);
  // Without the setting there is no such limit.
  CHECK_EQ(show("<a>&#x000000041;</a>"), "a\"A\"");
}

TEST("settings: opaque attributes are skipped, not read") {
  xml::Settings settings;
  settings.opaqueAttributes = true;
  checkRows({
    {"<a x=\"1\"/>", "a"},
    {"<a x=1 y>t</a>", "a\"t\""},
    {"<a x=\"1\" x=\"2\"/>", "a"},
    {"<a x='<' y=\"&bogus;\">t</a>", "a\"t\""},
    {"<a / >", "a"},
    {"<a/ >", "a"},
    {"<a\xc3\xa9>t</a\xc3\xa9>", "a\\xc3\\xa9\"t\""},
    {"<a x=\"1/>", "error: UNTERMINATED_ATTRIBUTE 9"},
    {"<a x=\"1\"", "error: UNTERMINATED_START_TAG 8"},
  }, settings);
}

TEST("Element lookups") {
  const std::string text =
      "<toc><file id=\"1\"><name> x </name></file><file id=\"2\"/><x/></toc>";
  xml::Element root;
  xml::Error error;
  REQUIRE(xml::parse(text.data(), text.size(), xml::Settings(), root, error));

  const xml::Element *file = root.findChild("file");
  REQUIRE(file != nullptr);
  std::string value;
  CHECK(file->attribute("id", value));
  CHECK_EQ(value, "1");
  CHECK(!file->attribute("other", value));
  REQUIRE(file->findChild("name") != nullptr);
  CHECK_EQ(file->findChild("name")->text, " x ");
  CHECK_EQ(file->findChild("name")->trimmedText(), "x");
  CHECK(file->findChild("missing") == nullptr);
  CHECK(root.findChild("name") == nullptr);

  std::vector<const xml::Element *> files = root.findChildren("file");
  REQUIRE(files.size() == 2u);
  CHECK(files[0] == file);
  CHECK(files[1]->attribute("id", value));
  CHECK_EQ(value, "2");
  CHECK(root.findChildren("name").empty());
  CHECK_EQ(root.children.size(), 3u);
}

TEST("attributes: a missing attribute differs from an empty one") {
  xml::Element root;
  xml::Error error;
  const std::string text = "<a x=\"\" y=\"1\"/>";
  REQUIRE(xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  std::string value = "unchanged";
  CHECK(root.attribute("x", value));
  CHECK_EQ(value, "");
  CHECK(root.attribute("y", value));
  CHECK_EQ(value, "1");
  value = "unchanged";
  CHECK(!root.attribute("z", value));
  CHECK_EQ(value, "unchanged");
  CHECK_EQ(root.attributes.size(), 2u);
  CHECK_EQ(root.attributes[0].first, "x");
  CHECK_EQ(root.attributes[1].first, "y");
}

TEST("a failed parse leaves an empty root, every call clears the error") {
  xml::Element root;
  xml::Error error;
  const std::string bad = "<a x='1'><b/>";
  CHECK(!xml::parse(bad.data(), bad.size(), xml::Settings(), root, error));
  CHECK_EQ(root.name, "");
  CHECK_EQ(root.text, "");
  CHECK(root.attributes.empty());
  CHECK(root.children.empty());
  CHECK_EQ(error.code, xml::Error::UNTERMINATED_ELEMENT);
  CHECK_EQ(error.element, "a");

  // A root that held a tree is replaced, and the error is cleared.
  const std::string good = "<a><b/></a>";
  REQUIRE(xml::parse(good.data(), good.size(), xml::Settings(), root, error));
  CHECK_EQ(root.children.size(), 1u);
  CHECK_EQ(error.code, xml::Error::NONE);
  CHECK(error.element.empty());
  CHECK(!xml::parse(bad.data(), bad.size(), xml::Settings(), root, error));
  CHECK(root.children.empty());
}

TEST("errors carry the names that the callers word") {
  xml::Element root;
  xml::Error error;
  std::string text = "<a><b></c></a>";
  CHECK(!xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(error.code, xml::Error::MISMATCHED_END_TAG);
  CHECK_EQ(error.element, "b");
  CHECK_EQ(error.detail, "c");
  text = "<a x='1' x='2'/>";
  CHECK(!xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(error.code, xml::Error::DUPLICATE_ATTRIBUTE);
  CHECK_EQ(error.detail, "x");
  text = "<a x/>";
  CHECK(!xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(error.code, xml::Error::EQUALS_EXPECTED);
  CHECK_EQ(error.detail, "x");
  text = "<a>&nbsp;</a>";
  CHECK(!xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(error.code, xml::Error::UNKNOWN_ENTITY);
  CHECK_EQ(error.detail, "nbsp");
  text = "<a>&#xD800;</a>";
  CHECK(!xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  CHECK_EQ(error.code, xml::Error::INVALID_CHAR_REFERENCE);
  CHECK_EQ(error.detail, "#xD800");
}

// The trees are those of Python's ElementTree, and documents that it
// refuses must be refused.
TEST("the XML reader agrees with ElementTree on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("xml");

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    xml::Element root;
    xml::Error error;
    bool ok = xml::parse(reinterpret_cast<const char *>(entry.input.data()),
                         entry.input.size(), xml::Settings(), root, error);
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok) {
      std::string text;
      dumpFixture(root, 0, text);
      CHECK_EQ(text, std::string(entry.expected.begin(), entry.expected.end()));
    }

    if (!ok) {
      CHECK(error.code != xml::Error::NONE);
      CHECK_EQ(root.name, std::string());
    }
  }
}

// The reader gives a reason when it fails, and neither a short document nor
// a damaged one makes it read outside of its buffer (the sanitizers tell).
TEST("every prefix and every changed byte of small documents") {
  const uint8_t changes[] = {0x01, 0x20, 0x80, 0xff};
  size_t tried = 0;

  for (const harness::Case &entry : harness::loadCases("xml")) {
    if (!entry.ok || entry.input.size() > 1200)
      continue;

    ut::Context context(entry.name);

    for (size_t length = 0; length <= entry.input.size(); length++) {
      xml::Element root;
      xml::Error error;

      if (!xml::parse(reinterpret_cast<const char *>(entry.input.data()),
                      length, xml::Settings(), root, error))
        CHECK(error.code != xml::Error::NONE);

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : changes) {
        std::vector<uint8_t> input = entry.input;
        input[i] ^= change;
        xml::Element root;
        xml::Error error;

        if (!xml::parse(reinterpret_cast<const char *>(input.data()),
                        input.size(), xml::Settings(), root, error))
          CHECK(error.code != xml::Error::NONE);

        tried++;
      }
    }
  }

  CHECK(tried > 3000);
}

TEST("character references at the edges of the allowed ranges") {
  struct Row {
    const char *reference;
    bool ok;
  };
  const Row rows[] = {{"&#x10FFFF;", true}, {"&#x110000;", false},
                      {"&#xD7FF;", true},   {"&#xD800;", false},
                      {"&#xDFFF;", false},  {"&#xE000;", true},
                      {"&#xFFFD;", true},   {"&#xFFFE;", false},
                      {"&#xFFFF;", false},  {"&#x0;", false},
                      {"&#1;", true},       {"&#x;", false},
                      {"&#xG;", false},     {"&#12a;", false},
                      {"&#x7f;", true},     {"&#x80;", true},
                      {"&#x7ff;", true},    {"&#x800;", true},
                      {"&#xffff;", false},  {"&#x10000;", true}};

  for (const Row &row : rows) {
    ut::Context context(row.reference);
    const std::string text = std::string("<a>") + row.reference + "</a>";
    xml::Element root;
    xml::Error error;
    CHECK_EQ(xml::parse(text.data(), text.size(), xml::Settings(), root, error),
             row.ok);

    if (!row.ok)
      CHECK_EQ(error.code, xml::Error::INVALID_CHAR_REFERENCE);
  }

  // The length of the UTF-8 of each.
  const struct {
    const char *reference;
    size_t length;
  } lengths[] = {{"&#x7f;", 1},  {"&#x80;", 2},   {"&#x7ff;", 2},
                 {"&#x800;", 3}, {"&#xffd;", 3},  {"&#xd7ff;", 3},
                 {"&#xe000;", 3}, {"&#x10000;", 4}, {"&#x10ffff;", 4}};

  for (const auto &row : lengths) {
    ut::Context context(row.reference);
    const std::string text = std::string("<a>") + row.reference + "</a>";
    xml::Element root;
    xml::Error error;
    REQUIRE(xml::parse(text.data(), text.size(), xml::Settings(), root, error));
    CHECK_EQ(root.text.size(), row.length);
  }
}
