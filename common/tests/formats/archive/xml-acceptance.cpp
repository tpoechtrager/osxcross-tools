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


// What the XML reader of the XAR table of contents (common/formats/archive/
// xml.h) accepts and refuses, and what it reports. Each row is a document and
// the tree it gives, or "error: <message>". The tests pin the behavior as it
// is, including the places where it differs from the XML specification or from
// the other XML readers of the repository; the comments name those places.

#include <string>
#include <vector>

#include "common/formats/archive/xml.h"
#include "common/tests/harness/xml-dump.h"
#include "test-framework/test.h"

namespace {

struct Row {
  std::string input;
  std::string expected;
};

std::string show(const std::string &input,
                 size_t maxElements = archive::DefaultXmlMaxElements) {
  archive::XmlNode root;
  std::string error;

  if (!archive::parseXml(reinterpret_cast<const uint8_t *>(input.data()),
                         input.size(), root, error, maxElements))
    return "error: " + error;

  return harness::dumpXml(root);
}

void checkRows(const std::vector<Row> &rows) {
  for (const Row &row : rows) {
    ut::Context context(ut::quoteBytes(row.input));
    CHECK_EQ(show(row.input), row.expected);
  }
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
    {"<1a/>", "error: name expected at offset 1"},
    {"<-a/>", "error: name expected at offset 1"},
    {"<.a/>", "error: name expected at offset 1"},
    {"<a 1x=\"v\"/>", "error: name expected at offset 3"},
    {"<a -x=\"v\"/>", "error: name expected at offset 3"},
    {"<a><1b/></a>", "error: name expected at offset 4"},
    {"<a></1a></a>", "error: name expected at offset 5"},
    {"<a>< b/></a>", "error: name expected at offset 4"},
    {"</a>", "error: name expected at offset 1"},
    {"<a></A>", "error: mismatched end tag at offset 6"},
  });
}

TEST("elements nested up to 64 levels are read") {
  CHECK_EQ(show(nested(64)).substr(0, 8), "a{a{a{a{");
  CHECK_EQ(show(nested(65)), "error: elements nested too deep at offset 192");
  // The depth counts elements, not the text or the comments between them.
  CHECK_EQ(show(nested(65) + "<!-- x -->"),
           "error: elements nested too deep at offset 192");
  CHECK_EQ(show("<r>" + nested(63) + "</r>").substr(0, 8), "r{a{a{a{");
  CHECK_EQ(show("<r>" + nested(64) + "</r>"),
           "error: elements nested too deep at offset 192");
}

TEST("the number of elements is limited, the root counts") {
  const std::string text = "<a><b/><b><c/></b></a>";
  CHECK_EQ(show(text, 4), "a{b,b{c}}");
  CHECK_EQ(show(text, 3), "error: too many elements at offset 10");
  CHECK_EQ(show("<a/>", 1), "a");
  CHECK_EQ(show("<a/>", 0), "error: too many elements at offset 0");
  // Attributes, text and comments are not elements.
  CHECK_EQ(show("<a x='1'>t<!-- c --><![CDATA[x]]></a>", 1),
           "a[x=1]\"tx\"");
  // The default allows four million elements.
  CHECK_EQ(archive::DefaultXmlMaxElements, 4000000u);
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
    {"", "error: no root element at offset 0"},
    {"\n", "error: no root element at offset 1"},
    {"<?xml?>", "error: no root element at offset 7"},
    {"text<a/>", "error: no root element at offset 0"},
    {"x", "error: no root element at offset 0"},
    {"<", "error: name expected at offset 1"},
    {"<a/><b/>", "error: data after the root element at offset 4"},
    {"<a></a><a></a>", "error: data after the root element at offset 7"},
    {"<a/>text", "error: data after the root element at offset 4"},
    {"<a/>x", "error: data after the root element at offset 4"},
    // The byte order mark is skipped once, and only at the start.
    {"\xef\xbb\xbf\xef\xbb\xbf<a/>", "error: no root element at offset 3"},
    {" \xef\xbb\xbf<a/>", "error: no root element at offset 1"},
    {"<a/>\xef\xbb\xbf", "error: data after the root element at offset 4"},
    {"<a>\xef\xbb\xbf</a>", "a\"\\xef\\xbb\\xbf\""},
    {"<a/><![CDATA[x]]>", "error: data after the root element at offset 4"},
    {"<![CDATA[x]]><a/>", "error: name expected at offset 1"},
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
    {"<!--><a/>", "error: unterminated comment at offset 9"},
    {"<!---><a/>", "error: unterminated comment at offset 10"},
    {"<a><!--></a>", "error: unterminated comment at offset 12"},
    {"<a><!---></a>", "error: unterminated comment at offset 13"},
    {"<?>", "error: unterminated processing instruction at offset 3"},
    {"<?>\n<a/>", "error: unterminated processing instruction at offset 8"},
    {"<a><?></a>", "error: unterminated processing instruction at offset 10"},
    // The offset of an unterminated item is the end of the input.
    {"<!-- unterminated <a/>", "error: unterminated comment at offset 22"},
    {"<?xml version=\"1.0\"",
     "error: unterminated processing instruction at offset 19"},
    {"<a/><?pi", "error: unterminated processing instruction at offset 8"},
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
     "error: unknown entity at offset 33"},
    // Only the "DOCTYPE" in capitals starts a declaration, and only one.
    // XML needs a space and a name after it; this reader does not.
    {"<!DOCTYPE><a/>", "a"},
    {"<!DOCTYPEa><a/>", "a"},
    {"<!doctype a><a/>", "error: name expected at offset 1"},
    {"<!DOCTYPE a><!DOCTYPE b><a/>", "error: name expected at offset 13"},
    {"<a/><!DOCTYPE a>", "error: data after the root element at offset 4"},
    {"<a><!DOCTYPE a></a>", "error: name expected at offset 4"},
    {"<a><!DOCTYPE a>t</a>", "error: name expected at offset 4"},
    {"<a/><!DOCTYPE a [x]>", "error: data after the root element at offset 4"},
    // An unterminated one reports the end of the input.
    {"<!DOCTYPE", "error: unterminated DOCTYPE at offset 9"},
    {"<!DOCTYPE a [ ><a/>", "error: unterminated DOCTYPE at offset 19"},
    {"<!DOCTYPE a [ \"><a/>", "error: unterminated DOCTYPE at offset 20"},
    {"<!DOCTYPE a \"><a/>", "error: unterminated DOCTYPE at offset 18"},
    {"<!DOCTYPE a [ ]", "error: unterminated DOCTYPE at offset 15"},
    {"<!DOCTYPE a [ ]>", "error: no root element at offset 16"},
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
    {"<a x=\"1\" x=\"2\"/>", "error: attribute given twice at offset 14"},
    {"<a x=\"1\"y=\"2\"/>",
     "error: white space expected between attributes at offset 8"},
    {"<a x/>", "error: '=' expected after an attribute name at offset 4"},
    {"<a x=1/>", "error: quoted attribute value expected at offset 5"},
    {"<a x=/>", "error: quoted attribute value expected at offset 5"},
    {"<a x='<'/>", "error: '<' in an attribute value at offset 6"},
    {"<a x=\"<![CDATA[x]]>\"/>",
     "error: '<' in an attribute value at offset 6"},
    {"<a x=\"&bogus;\"/>", "error: unknown entity at offset 6"},
    {"<a x=\"a", "error: unterminated attribute value at offset 7"},
    {"<a x='1", "error: unterminated attribute value at offset 7"},
    {"<a x='", "error: unterminated attribute value at offset 6"},
    {"<a /x/>", "error: '>' expected after '/' at offset 3"},
    {"<a / >", "error: '>' expected after '/' at offset 3"},
    {"<a/ >", "error: '>' expected after '/' at offset 2"},
    {"<a", "error: unterminated start tag at offset 2"},
    {"<a x='1'", "error: unterminated start tag at offset 8"},
  });
}

TEST("attributes: a missing attribute differs from an empty one") {
  archive::XmlNode root;
  std::string error;
  const std::string text = "<a x=\"\" y=\"1\"/>";
  REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(text.data()),
                            text.size(), root, error));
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

TEST("predefined entities") {
  checkRows({
    {"<a>&amp;&lt;&gt;&quot;&apos;</a>", "a\"&<>\"'\""},
    {"<a>&amp;amp;</a>", "a\"&amp;\""},
    {"<a>&lt;b/&gt;</a>", "a\"<b/>\""},
    {"<a>&bogus;</a>", "error: unknown entity at offset 3"},
    {"<a>&AMP;</a>", "error: unknown entity at offset 3"},
    {"<a>&Amp;</a>", "error: unknown entity at offset 3"},
    {"<a>&;</a>", "error: unknown entity at offset 3"},
    {"<a>&#;</a>", "error: unknown entity at offset 3"},
    {"<a>&amp x;</a>", "error: unknown entity at offset 3"},
    {"<a>&amp</a>", "error: unterminated entity at offset 3"},
    {"<a>x &amp</a>", "error: unterminated entity at offset 5"},
    // A reference of up to 12 characters between '&' and ';' is looked at.
    {"<a>&abcdefghijk;</a>", "error: unknown entity at offset 3"},
    {"<a>&abcdefghijkl;</a>", "error: unknown entity at offset 3"},
    {"<a>&abcdefghijklm;</a>", "error: unterminated entity at offset 3"},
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
    {"<a>&#0;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x0;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#xD800;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#xDFFF;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#xFFFE;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#xFFFF;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x110000;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#1114112;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#12345678;</a>", "error: invalid character reference at offset 3"},
    // Only digits, a lower case 'x' and hexadecimal digits are allowed.
    {"<a>&#x;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#X41;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#-65;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#+65;</a>", "error: invalid character reference at offset 3"},
    {"<a>&# 65;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#\t65;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#65 ;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x0x41;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x0X41;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x+41;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#xg;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#6a;</a>", "error: invalid character reference at offset 3"},
    {"<a>&#x41g;</a>", "error: invalid character reference at offset 3"},
    // Leading zeros are digits: up to 12 characters after '&' in all.
    {"<a>&#0000000065;</a>", "a\"A\""},
    {"<a>&#x00000041;</a>", "a\"A\""},
    {"<a>&#x000000041;</a>", "a\"A\""},
    {"<a>&#x0000000041;</a>", "a\"A\""},
    {"<a>&#x00000000041;</a>", "error: unterminated entity at offset 3"},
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
    {"<a><![cdata[x]]></a>", "error: name expected at offset 4"},
    {"<a><![CDATA[x</a>", "error: unterminated CDATA section at offset 17"},
    {"<a><![CDATA[x]]</a>", "error: unterminated CDATA section at offset 19"},
    {"<a>><</a>", "error: name expected at offset 5"},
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
           "error: data after the root element at offset 4");
  CHECK_EQ(show(std::string("<a\0/>", 5)),
           "error: white space expected between attributes at offset 2");
}

TEST("errors: message and byte offset") {
  checkRows({
    {"<a>", "error: unterminated element at offset 3"},
    {"<a><b>", "error: unterminated element at offset 6"},
    {"<a>text", "error: unterminated element at offset 7"},
    {"<a><b></a>", "error: mismatched end tag at offset 9"},
    {"<a></b>", "error: mismatched end tag at offset 6"},
    {"<a>t</a x>", "error: '>' expected in the end tag at offset 8"},
    {"<a x", "error: '=' expected after an attribute name at offset 4"},
    {"<a/>text", "error: data after the root element at offset 4"},
  });
  // Only the first problem is kept.
  CHECK_EQ(show("<a>&bogus;&#0;"), "error: unknown entity at offset 3");
}

TEST("a failed parse leaves an empty root and a message, a good one keeps it") {
  archive::XmlNode root;
  std::string error;
  const std::string bad = "<a x='1'><b/>";
  CHECK(!archive::parseXml(reinterpret_cast<const uint8_t *>(bad.data()),
                           bad.size(), root, error));
  CHECK_EQ(root.name, "");
  CHECK_EQ(root.text, "");
  CHECK(root.attributes.empty());
  CHECK(root.children.empty());
  CHECK(!error.empty());

  // A root that held a tree is replaced; an error text of an earlier call
  // is not cleared by a successful one.
  const std::string good = "<a><b/></a>";
  REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(good.data()),
                            good.size(), root, error));
  CHECK_EQ(root.children.size(), 1u);
  CHECK(!error.empty());
  error.clear();
  REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(good.data()),
                            good.size(), root, error));
  CHECK(error.empty());
  CHECK(!archive::parseXml(reinterpret_cast<const uint8_t *>(bad.data()),
                           bad.size(), root, error));
  CHECK(root.children.empty());
}
