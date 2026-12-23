/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// The XML reader of xc-project-build (src/project/xml.h): the settings it
// gives the shared reader of common (what it accepts and refuses) and its
// messages. Each row is a document and the tree it gives, or
// "error: <message>". The rules of the reader itself are tested in
// common/tests/base/xml/.

#include <string>
#include <vector>

#include "common/tests/harness/xml-dump.h"
#include "project/xml.h"
#include "test-framework/test.h"

namespace {

struct Row {
  std::string input;
  std::string expected;
};

std::string show(const std::string &input) {
  xml::Element root;
  std::string error;

  if (!project::readXml(input, root, error))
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

TEST("a workspace as Xcode writes it") {
  CHECK_EQ(show("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                "<Workspace\n"
                "   version = \"1.0\">\n"
                "   <FileRef\n"
                "      location = \"group:App/App.xcodeproj\">\n"
                "   </FileRef>\n"
                "</Workspace>\n"),
           "Workspace[version=1.0]{FileRef[location=group:App/App.xcodeproj]"
           "\"\\n   \"}\"\\n   \\n\"");
}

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
    // A digit, '-' or '.' does not start a name in XML 1.0.
    {"<1a/>", "error: line 1: expected a name"},
    {"<-a/>", "error: line 1: expected a name"},
    {"<.a/>", "error: line 1: expected a name"},
    {"<a 1x=\"v\"/>", "error: line 1: expected a name"},
    {"<a -x=\"v\"/>", "error: line 1: expected a name"},
    {"<a><1b/></a>", "error: line 1: expected a name"},
    {"<a></1a></a>", "error: line 1: expected a name"},
    {"<a>< b/></a>", "error: line 1: expected a name"},
    {"</a>", "error: line 1: expected a name"},
    {"<a></A>", "error: line 1: </A> closes <a>"},
  });
}

TEST("elements nested up to 256 levels are read, no limit of the count") {
  CHECK_EQ(show(nested(256)).substr(0, 8), "a{a{a{a{");
  CHECK_EQ(show(nested(257)), "error: line 1: elements are nested too deeply");
  // The depth counts elements, not the text or the comments between them.
  CHECK_EQ(show(nested(257) + "<!-- x -->"),
           "error: line 1: elements are nested too deeply");
  CHECK_EQ(show("<r>" + nested(255) + "</r>").substr(0, 8), "r{a{a{a{");
  CHECK_EQ(show("<r>" + nested(256) + "</r>"),
           "error: line 1: elements are nested too deeply");
  // The depth is checked before the attributes of the tag are read.
  CHECK_EQ(show(nested(256).substr(0, 3 * 256) + "<b x=1/>"),
           "error: line 1: elements are nested too deeply");

  std::string many = "<a>";

  for (int i = 0; i < 200000; ++i)
    many += "<b/>";

  xml::Element root;
  std::string error;
  REQUIRE(project::readXml(many + "</a>", root, error));
  CHECK_EQ(root.children.size(), 200000u);
}

TEST("the document: BOM, misc items, one root element, DOCTYPE") {
  checkRows({
    {"<a/>", "a"},
    {"<a/>\n", "a"},
    {"\n\t <a/> \n", "a"},
    {"\xef\xbb\xbf<a/>", "a"},
    {"<?xml version=\"1.0\"?><a/>", "a"},
    {"<?xml version=\"1.0\"?>\n<?pi x?><!-- c --><a/><?pi y?><!-- d -->\n",
     "a"},
    {"", "error: line 1: no root element"},
    {"\n", "error: line 2: no root element"},
    {"<?xml?>", "error: line 1: no root element"},
    {"<?>", "error: line 1: unterminated processing instruction"},
    {"text<a/>", "error: line 1: expected an element"},
    {"x", "error: line 1: expected an element"},
    {"<", "error: line 1: expected a name"},
    {"<a/><b/>", "error: line 1: text after the root element"},
    {"<a></a><a></a>", "error: line 1: text after the root element"},
    {"<a/>text", "error: line 1: text after the root element"},
    {"<a/>x", "error: line 1: text after the root element"},
    {"<a/><![CDATA[x]]>", "error: line 1: text after the root element"},
    // A tag after the root is refused at its '<', whatever follows.
    {"<a/><", "error: line 1: text after the root element"},
    {"<a/></", "error: line 1: text after the root element"},
    {"<a/><!x", "error: line 1: text after the root element"},
    {"<a/>\n<1", "error: line 2: text after the root element"},
    {"<![CDATA[x]]><a/>", "error: line 1: expected a name"},
    // The byte order mark is skipped once, and only at the start.
    {"\xef\xbb\xbf\xef\xbb\xbf<a/>", "error: line 1: expected an element"},
    {" \xef\xbb\xbf<a/>", "error: line 1: expected an element"},
    {"<a/>\xef\xbb\xbf", "error: line 1: text after the root element"},
    {"<a>\xef\xbb\xbf</a>", "a\"\\xef\\xbb\\xbf\""},
  });
}

TEST("DOCTYPE may stand anywhere, no internal subset") {
  checkRows({
    {"<!DOCTYPE a><a/>", "a"},
    {"<!DOCTYPE a>\n<a/>", "a"},
    {"<!DOCTYPE a SYSTEM \"a.dtd\"><a/>", "a"},
    {"<!DOCTYPE a ><a/>", "a"},
    {"<!DOCTYPE><a/>", "a"},
    {"<!DOCTYPEa><a/>", "a"},
    {"<?xml?><!DOCTYPE a><a/>", "a"},
    {"<!-- c --><!DOCTYPE a><a/>", "a"},
    {"<!DOCTYPE a><!-- c --><?pi?>\n<a/>", "a"},
    // Not only in front of the root element: repeated, in an element and
    // after the root element.
    {"<!DOCTYPE a><!DOCTYPE b><a/>", "a"},
    {"<a/><!DOCTYPE a>", "a"},
    {"<a><!DOCTYPE a></a>", "a"},
    {"<a><!DOCTYPE a>t</a>", "a\"t\""},
    // A quoted string may hold '>' and '['.
    {"<!DOCTYPE a SYSTEM \"a>b\"><a/>", "a"},
    {"<!DOCTYPE a SYSTEM 'a>b'><a/>", "a"},
    {"<!DOCTYPE a SYSTEM \"[\"><a/>", "a"},
    {"<!DOCTYPE a \"><a/>", "error: line 1: unterminated DOCTYPE"},
    // A '[' outside of a quoted string starts an internal subset, which is
    // refused.
    {"<!DOCTYPE a [<!ENTITY x \"y\">]><a/>",
     "error: line 1: a DOCTYPE with an internal subset is not supported"},
    {"<!DOCTYPE a [ ]><a/>",
     "error: line 1: a DOCTYPE with an internal subset is not supported"},
    {"<!DOCTYPE a [ ><a/>",
     "error: line 1: a DOCTYPE with an internal subset is not supported"},
    {"<!DOCTYPE a\n[ ]>\n<a/>",
     "error: line 1: a DOCTYPE with an internal subset is not supported"},
    {"<a>\n<!DOCTYPE a [x]>\n</a>",
     "error: line 2: a DOCTYPE with an internal subset is not supported"},
    {"<a/><!DOCTYPE a [x]>",
     "error: line 1: a DOCTYPE with an internal subset is not supported"},
    {"<!doctype a><a/>", "error: line 1: expected a name"},
    {"<!DOCTYPE", "error: line 1: unterminated DOCTYPE"},
    {"<!DOCTYPE a\n\n", "error: line 1: unterminated DOCTYPE"},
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
    {"<!--><a/>", "error: line 1: unterminated comment"},
    {"<!---><a/>", "error: line 1: unterminated comment"},
    {"<a><!--></a>", "error: line 1: unterminated comment"},
    {"<a><!---></a>", "error: line 1: unterminated comment"},
    {"<?>\n<a/>", "error: line 1: unterminated processing instruction"},
    {"<a><?></a>", "error: line 1: unterminated processing instruction"},
    // An unterminated one reports the line where it starts.
    {"<!-- unterminated <a/>", "error: line 1: unterminated comment"},
    {"<a>\n<!-- x\n</a>", "error: line 2: unterminated comment"},
    {"<a>\n<?pi\n</a>",
     "error: line 2: unterminated processing instruction"},
    {"<?xml version=\"1.0\"",
     "error: line 1: unterminated processing instruction"},
    {"<a/><?pi", "error: line 1: unterminated processing instruction"},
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
    {"<a x=\"1\" x=\"2\"/>", "error: line 1: the attribute x is given twice"},
    {"<a x=\"1\"y=\"2\"/>", "error: line 1: expected '>' or an attribute"},
    {"<a x/>", "error: line 1: expected '=' after the attribute x"},
    {"<a x=1/>", "error: line 1: expected a quoted attribute value"},
    {"<a x=/>", "error: line 1: expected a quoted attribute value"},
    {"<a x='<'/>", "error: line 1: '<' in an attribute value"},
    {"<a x=\"<![CDATA[x]]>\"/>", "error: line 1: '<' in an attribute value"},
    {"<a x=\"&bogus;\"/>", "error: line 1: unknown entity &bogus;"},
    {"<a x=\"a", "error: line 1: unterminated attribute value"},
    {"<a x='1", "error: line 1: unterminated attribute value"},
    {"<a x='", "error: line 1: unterminated attribute value"},
    {"<a /x/>", "error: line 1: expected a name"},
    {"<a / >", "error: line 1: expected a name"},
    {"<a/ >", "error: line 1: expected '>' or an attribute"},
    {"<a", "error: line 1: expected '>' or an attribute"},
    {"<a x='1'", "error: line 1: expected '>' or an attribute"},
  });
}

TEST("predefined entities") {
  checkRows({
    {"<a>&amp;&lt;&gt;&quot;&apos;</a>", "a\"&<>\"'\""},
    {"<a>&amp;amp;</a>", "a\"&amp;\""},
    {"<a>&lt;b/&gt;</a>", "a\"<b/>\""},
    {"<a>&bogus;</a>", "error: line 1: unknown entity &bogus;"},
    {"<a>&AMP;</a>", "error: line 1: unknown entity &AMP;"},
    {"<a>&Amp;</a>", "error: line 1: unknown entity &Amp;"},
    {"<a>&;</a>", "error: line 1: unknown entity &;"},
    {"<a>&#;</a>", "error: line 1: unknown entity &#;"},
    {"<a>&amp x;</a>", "error: line 1: unknown entity &amp x;"},
    {"<a>&amp</a>", "error: line 1: invalid reference"},
    {"<a>x &amp</a>", "error: line 1: invalid reference"},
    // A reference of up to 12 characters between '&' and ';' is looked at.
    {"<a>&abcdefghijkl;</a>", "error: line 1: unknown entity &abcdefghijkl;"},
    {"<a>&abcdefghijklm;</a>", "error: line 1: invalid reference"},
    // The line is that of the '&'.
    {"<a>&a\nb;</a>", "error: line 1: unknown entity &a\nb;"},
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
    // NUL, the surrogates, U+FFFE, U+FFFF and what is above U+10FFFF are
    // refused.
    {"<a>&#xFFFE;</a>", "error: line 1: invalid character reference &#xFFFE;"},
    {"<a>&#xFFFF;</a>", "error: line 1: invalid character reference &#xFFFF;"},
    {"<a>&#0;</a>", "error: line 1: invalid character reference &#0;"},
    {"<a>&#x0;</a>", "error: line 1: invalid character reference &#x0;"},
    {"<a>&#xD800;</a>", "error: line 1: invalid character reference &#xD800;"},
    {"<a>&#xDFFF;</a>", "error: line 1: invalid character reference &#xDFFF;"},
    {"<a>&#x110000;</a>",
     "error: line 1: invalid character reference &#x110000;"},
    {"<a>&#1114112;</a>",
     "error: line 1: invalid character reference &#1114112;"},
    {"<a>&#12345678;</a>",
     "error: line 1: invalid character reference &#12345678;"},
    {"<a>&#x;</a>", "error: line 1: invalid character reference &#x;"},
    {"<a>&#X41;</a>", "error: line 1: invalid character reference &#X41;"},
    {"<a>&#-65;</a>", "error: line 1: invalid character reference &#-65;"},
    {"<a>&#+65;</a>", "error: line 1: invalid character reference &#+65;"},
    {"<a>&# 65;</a>", "error: line 1: invalid character reference &# 65;"},
    {"<a>&#65 ;</a>", "error: line 1: invalid character reference &#65 ;"},
    {"<a>&#x+41;</a>", "error: line 1: invalid character reference &#x+41;"},
    {"<a>&#xg;</a>", "error: line 1: invalid character reference &#xg;"},
    {"<a>&#6a;</a>", "error: line 1: invalid character reference &#6a;"},
    {"<a>&#x41g;</a>", "error: line 1: invalid character reference &#x41g;"},
    // XML 1.0 allows nothing but digits: no leading white space, no "0x".
    {"<a>&#\t65;</a>", "error: line 1: invalid character reference &#\t65;"},
    {"<a>&#\n65;</a>", "error: line 1: invalid character reference &#\n65;"},
    {"<a>&#x0x41;</a>", "error: line 1: invalid character reference &#x0x41;"},
    {"<a>&#x0X41;</a>", "error: line 1: invalid character reference &#x0X41;"},
    // Leading zeros are digits: up to 12 characters after '&' in all.
    {"<a>&#0000000065;</a>", "a\"A\""},
    {"<a>&#x000000041;</a>", "a\"A\""},
    {"<a>&#x0000000041;</a>", "a\"A\""},
    {"<a>&#x00000000041;</a>", "error: line 1: invalid reference"},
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
    {"<a><![cdata[x]]></a>", "error: line 1: expected a name"},
    {"<a><![CDATA[x</a>", "error: line 1: unterminated CDATA section"},
    {"<a><![CDATA[x]]</a>", "error: line 1: unterminated CDATA section"},
    {"<a>\n<![CDATA[x\n</a>", "error: line 2: unterminated CDATA section"},
    {"<a>><</a>", "error: line 1: expected a name"},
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
           "error: line 1: text after the root element");
  CHECK_EQ(show(std::string("<a\0/>", 5)),
           "error: line 1: expected '>' or an attribute");
}

TEST("errors: the line of the failure") {
  checkRows({
    {"<a>", "error: line 1: unterminated element a"},
    {"<a><b>", "error: line 1: unterminated element b"},
    {"<a>text", "error: line 1: unterminated element a"},
    {"<a><b></a>", "error: line 1: </a> closes <b>"},
    {"<a>\n<b>\n</a>", "error: line 3: </a> closes <b>"},
    {"<a>\n\n<b></c></a>", "error: line 3: </c> closes <b>"},
    {"<a>\n\n<b>\n", "error: line 4: unterminated element b"},
    {"<a>\n\n</a x>", "error: line 3: expected '>'"},
    {"<a>\n&bogus;\n</a>", "error: line 2: unknown entity &bogus;"},
    {"<a x='\n<'/>", "error: line 2: '<' in an attribute value"},
    {"<a\nx='1\n2", "error: line 3: unterminated attribute value"},
    {"<a\n\n  x=>", "error: line 3: expected a quoted attribute value"},
    {"<a\n\n  x", "error: line 3: expected '=' after the attribute x"},
    {"\n\n<a/>\n\nx", "error: line 5: text after the root element"},
    {"\n\n\nx<a/>", "error: line 4: expected an element"},
    {"<a>\n\n<>", "error: line 3: expected a name"},
    {"<a/>\n\n<b/>", "error: line 3: text after the root element"},
  });
  // Only the first problem is kept.
  CHECK_EQ(show("<a>&bogus;&#0;"), "error: line 1: unknown entity &bogus;");
}

TEST("a failed parse leaves an empty root, a good one clears the message") {
  xml::Element root;
  std::string error;
  CHECK(!project::readXml("<a x='1'><b/>", root, error));
  CHECK_EQ(root.name, "");
  CHECK_EQ(root.text, "");
  CHECK(root.attributes.empty());
  CHECK(root.children.empty());
  CHECK(!error.empty());

  // The message of an earlier call is cleared at the start of the next.
  REQUIRE(project::readXml("<a><b/></a>", root, error));
  CHECK_EQ(root.children.size(), 1u);
  CHECK(error.empty());

  CHECK(!project::readXml("<a>", root, error));
  CHECK(root.children.empty());
}
