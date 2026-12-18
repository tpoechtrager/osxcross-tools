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


// What the XML reader of the property lists (common/plist/plist.h) accepts and
// refuses at the level of XML: tags, attributes, comments, DOCTYPE, entities,
// character references, CDATA and the encoding. The reader has no tree: it
// reads the elements of a property list one after the other, takes the text of
// an element up to its end tag and reports nothing but success. Each row is
// a document and the value it gives, or "reject". The tests pin the behavior
// as it is, including the places where it differs from the XML specification
// or from the other XML readers of the repository; the comments name those
// places.

#include <string>
#include <vector>

#include "common/plist/plist.h"
#include "test-framework/test.h"

namespace {

struct Row {
  std::string input;
  std::string expected;
};

// "S" and a string, "T" and the type (see plist::Value::Type) and the text for
// other scalars, "[...]" and "{key:value,...}".
std::string canonical(const plist::Value &value) {
  switch (value.type) {
  case plist::Value::NONE:
    return "none";
  case plist::Value::STRING:
    return "S" + ut::quoteBytes(value.string);
  case plist::Value::ARRAY: {
    std::string out = "[";

    for (size_t i = 0; i < value.values.size(); ++i)
      out += (i ? "," : "") + canonical(value.values[i]);

    return out + "]";
  }
  case plist::Value::DICT: {
    std::string out = "{";

    for (size_t i = 0; i < value.values.size(); ++i)
      out += (i ? "," : "") + ut::quoteBytes(value.keys[i]) + ":" +
             canonical(value.values[i]);

    return out + "}";
  }
  default:
    return "T" + std::to_string(value.type) + ut::quoteBytes(value.string);
  }
}

std::string show(const std::string &input) {
  plist::Value value;

  if (!plist::parse(input, value))
    return "reject";

  return canonical(value);
}

// A document with one <string> element.
std::string stringDocument(const std::string &content) {
  return "<plist><string>" + content + "</string></plist>";
}

void checkRows(const std::vector<Row> &rows) {
  for (const Row &row : rows) {
    ut::Context context(ut::quoteBytes(row.input));
    CHECK_EQ(show(row.input), row.expected);
  }
}

} // unnamed namespace

TEST("the document: one value, usually in <plist>, then nothing") {
  checkRows({
    {"<plist version=\"1.0\"><string>x</string></plist>", "S\"x\""},
    {"<plist><string>x</string></plist>", "S\"x\""},
    {"<string>x</string>", "S\"x\""},
    {"<?xml version=\"1.0\"?><plist><string>x</string></plist>", "S\"x\""},
    {"\xef\xbb\xbf<plist><string>x</string></plist>", "S\"x\""},
    {"<plist><string>x</string></plist>\n\n", "S\"x\""},
    {"<plist/>", "reject"},
    {"<plist version=\"1.0\"/>", "reject"},
    {"<plist></plist>", "reject"},
    {"<string>x</string><string>y</string>", "reject"},
    {"<plist><string>x</string></plist><plist><string>y</string></plist>",
     "reject"},
    {"<plist><string>x</string>junk</plist>", "reject"},
    {"<plist>junk<string>x</string></plist>", "reject"},
    {"<plist><string>x</string></plist>junk", "reject"},
    {"<plist><string>x</string>", "reject"},
    {"", "reject"},
    // A byte order mark only at the start, once.
    {"\xef\xbb\xbf\xef\xbb\xbf<plist><string>x</string></plist>", "reject"},
  });
  // NUL bytes at the end of the data are ignored, as Apple's codesign does
  // for the Info.plist of some binaries; elsewhere a NUL is a character.
  CHECK_EQ(show(std::string("<plist><string>x</string></plist>\0\0", 36)),
           "S\"x\"");
  CHECK_EQ(show(std::string("<plist><string>x</string></plist>\0 ", 35)),
           "reject");
  CHECK_EQ(show(std::string("<plist><string>\0x</string></plist>", 34)),
           "S\"\\x00x\"");
}

TEST("<plist> may have attributes, which are not read") {
  checkRows({
    // Anything between the name and the '>' that has no unbalanced quote.
    {"<plist version=\"1.0\"><string>x</string></plist>", "S\"x\""},
    {"<plist version=1.0><string>x</string></plist>", "S\"x\""},
    {"<plist version \"1.0\"><string>x</string></plist>", "S\"x\""},
    {"<plist version=\"1.0\" version=\"2\"><string>x</string></plist>",
     "S\"x\""},
    {"<plist version=\"1.0\"x=\"y\"><string>x</string></plist>", "S\"x\""},
    {"<plist version=\"a>b\"><string>x</string></plist>", "S\"x\""},
    {"<plist version='<'><string>x</string></plist>", "S\"x\""},
    {"<plist version=\"&bogus;\"><string>x</string></plist>", "S\"x\""},
    {"<plist \xc3\xa9=\"1\"><string>x</string></plist>", "S\"x\""},
    {"<plist version=\"1.0", "reject"},
    // No other element may have one, not even when it is empty.
    {"<string a=\"b\">x</string>", "reject"},
    {"<plist><string x=\"1\"/></plist>", "reject"},
    {"<plist><string x=\"1\">a</string></plist>", "reject"},
    {"<plist><array><true x=\"1\"/></array></plist>", "reject"},
    {"<plist><dict><key x=\"1\">a</key><string>x</string></dict></plist>",
     "reject"},
    // The end tag has nothing after its name but white space.
    {"<plist><string>a</string ></plist>", "S\"a\""},
    {"<plist><string>a</string x></plist>", "reject"},
    {"<plist><string>a</string x=\"1\"></plist>", "reject"},
    {"<plist><string>a</ string></plist>", "reject"},
    {"<plist><string>a</String></plist>", "reject"},
    {"<plist><string>a</strin></plist>", "reject"},
  });
}

TEST("tag names follow XML 1.0, the rest of the tag is attributes") {
  checkRows({
    {"<PLIST><string>x</string></PLIST>", "reject"},
    {"< plist><string>x</string></plist>", "reject"},
    {"<plist><string>x</ string></plist>", "reject"},
    {"<plist.><string>x</string></plist>", "reject"},
    {"<plist:><string>x</string></plist>", "reject"},
    {"<plist><string-x>x</string-x></plist>", "reject"},
    // A digit, '-' or '.' does not start a name; a byte from 0x80 is a name
    // character.
    {"<1plist><string>x</string></1plist>", "reject"},
    {"<plist><-string>x</-string></plist>", "reject"},
    {"<plist\xc3\xa9><string>x</string></plist>", "reject"},
    {"<plist><string\xc3\xa9>x</string></plist>", "reject"},
    {"<plist><string>x</string\xc3\xa9></plist>", "reject"},
    // The name ends before a byte of another kind, which then is read as
    // the start of the attributes; they need no white space in front.
    {"<plist\"x\"><string>x</string></plist>", "S\"x\""},
    {"<plist=><string>x</string></plist>", "S\"x\""},
    {"<plist><true\"x\"/></plist>", "reject"},
    {"<plist><true/x></plist>", "reject"},
  });
}

TEST("empty elements: the last character before '>' is a '/'") {
  checkRows({
    {"<plist><string/></plist>", "S\"\""},
    {"<plist><string /></plist>", "S\"\""},
    // Unlike the other readers, white space after the '/' is allowed.
    {"<plist><string / ></plist>", "S\"\""},
    {"<plist><string/ ></plist>", "S\"\""},
    {"<plist><dict/></plist>", "{}"},
    {"<plist><dict></dict></plist>", "{}"},
    {"<plist><array><true/><false/><true /><false / ></array></plist>",
     "[T4\"\",T4\"\",T4\"\",T4\"\"]"},
    {"<plist><array><true></true></array></plist>", "[T4\"\"]"},
    {"<plist><array><true>x</true></array></plist>", "reject"},
    {"<plist><dict><key/><string>x</string></dict></plist>", "{\"\":S\"x\"}"},
    {"<plist><array><integer/></array></plist>", "reject"},
    {"<plist/>", "reject"},
  });
}

TEST("comments and processing instructions") {
  checkRows({
    {"<!-- c --><plist><string>x</string></plist>", "S\"x\""},
    {"<plist><!-- c --><string>x</string></plist>", "S\"x\""},
    {"<plist><string>x</string><!-- c --></plist>", "S\"x\""},
    {"<plist><string>x</string></plist><!-- c --><?pi?><!DOCTYPE a>\n",
     "S\"x\""},
    {"<plist><?pi?><string>x</string></plist>", "S\"x\""},
    // Between the elements of a container, before and after each of them.
    {"<plist><dict><!-- c --><key>a</key><!-- c --><string>x</string>"
     "<!-- c --></dict></plist>",
     "{\"a\":S\"x\"}"},
    {"<plist><dict><?pi?><key>a</key><?pi?><string>x</string><?pi?></dict>"
     "</plist>",
     "{\"a\":S\"x\"}"},
    // In the text of an element only comments are skipped.
    {"<plist><string>a<!-- c -->b</string></plist>", "S\"ab\""},
    {"<plist><string>a<!-- c --></string></plist>", "S\"a\""},
    {"<plist><dict><key>a<!-- c -->b</key><string>x</string></dict></plist>",
     "{\"ab\":S\"x\"}"},
    {"<plist><string>a<?pi?>b</string></plist>", "reject"},
    {"<plist><string>a<!DOCTYPE x>b</string></plist>", "reject"},
    // The end is searched from the start of the item, so that "<!-->",
    // "<!--->" and "<?>" are complete comments and instructions. XML does not
    // allow them.
    {"<!--><plist><string>x</string></plist>", "S\"x\""},
    {"<!---><plist><string>x</string></plist>", "S\"x\""},
    {"<?><plist><string>x</string></plist>", "S\"x\""},
    {"<plist><string>a<!--></string></plist>", "S\"a\""},
    {"<plist><string>a<!---></string></plist>", "S\"a\""},
    {"<!-- c <plist><string>x</string></plist>", "reject"},
    {"<plist><string>a<!-- c</string></plist>", "reject"},
  });
}

TEST("DOCTYPE between the elements, quoted strings and subset skipped") {
  checkRows({
    {"<!DOCTYPE plist><plist><string>x</string></plist>", "S\"x\""},
    {"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
     "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
     "<plist version=\"1.0\"><string>x</string></plist>",
     "S\"x\""},
    // Wherever white space, a comment or an instruction may stand between
    // elements: repeated, after the root element and in a container.
    {"<!DOCTYPE plist><!DOCTYPE plist><plist><string>x</string></plist>",
     "S\"x\""},
    {"<plist><string>x</string></plist><!DOCTYPE a>", "S\"x\""},
    {"<plist><!DOCTYPE a><string>x</string></plist>", "S\"x\""},
    {"<plist><dict><!DOCTYPE a><key>a</key><!DOCTYPE a><string>x</string>"
     "<!DOCTYPE a></dict></plist>",
     "{\"a\":S\"x\"}"},
    {"<!doctype plist><plist><string>x</string></plist>", "reject"},
    {"<!DOCTYPE plist", "reject"},
    // A quoted string may hold '>' and brackets.
    {"<!DOCTYPE plist SYSTEM \"a>b\"><plist><string>x</string></plist>",
     "S\"x\""},
    {"<!DOCTYPE plist SYSTEM 'a>b'><plist><string>x</string></plist>",
     "S\"x\""},
    {"<!DOCTYPE plist \"><plist><string>x</string></plist>", "reject"},
    // An internal subset is skipped up to its closing bracket; the brackets
    // nest and a '>' or a bracket in a quoted string does not count.
    // Declarations in it are not read: an entity stays unknown.
    {"<!DOCTYPE plist [<!ENTITY x \"y\">]><plist><string>x</string></plist>",
     "S\"x\""},
    {"<!DOCTYPE plist [<!ENTITY x \"y\">]><plist><string>&x;</string></plist>",
     "reject"},
    {"<!DOCTYPE plist [ \"]\" ]><plist><string>x</string></plist>", "S\"x\""},
    {"<!DOCTYPE plist [ <!ENTITY e \"x]y\"> ]><plist><string>x</string>"
     "</plist>",
     "S\"x\""},
    {"<!DOCTYPE plist [ <![INCLUDE[ x ]]> ]><plist><string>x</string></plist>",
     "S\"x\""},
    {"<!DOCTYPE plist [ [ ] ]><plist><string>x</string></plist>", "S\"x\""},
    {"<!DOCTYPE plist [ ><plist><string>x</string></plist>", "reject"},
    {"<!DOCTYPE plist [ ]", "reject"},
  });
}

TEST("text: CDATA, references, end tags, no child elements") {
  checkRows({
    {stringDocument("a<![CDATA[<&>]]>b"), "S\"a<&>b\""},
    {stringDocument("<![CDATA[]]>"), "S\"\""},
    {stringDocument("<![CDATA[x]]]]>"), "S\"x]]\""},
    {stringDocument("<![CDATA[&amp;]]>"), "S\"&amp;\""},
    {stringDocument("<![CDATA[x"), "reject"},
    {stringDocument("a<![CDATA["), "reject"},
    {stringDocument("<![cdata[x]]>"), "reject"},
    {stringDocument("]]>"), "S\"]]>\""},
    {stringDocument("a>b"), "S\"a>b\""},
    {stringDocument("a<b"), "reject"},
    {stringDocument("a<b/>c"), "reject"},
    {stringDocument("a<b>x</b>c"), "reject"},
    // Line ends and control characters are kept.
    {stringDocument("\r\n\r"), "S\"\\x0d\\x0a\\x0d\""},
    {stringDocument("\x01\x02"), "S\"\\x01\\x02\""},
    // A CDATA section outside an element is not allowed.
    {"<![CDATA[x]]><plist><string>x</string></plist>", "reject"},
    {"<plist><dict><![CDATA[x]]></dict></plist>", "reject"},
  });
}

TEST("entities and character references") {
  checkRows({
    {stringDocument("a&amp;&lt;&gt;&quot;&apos;"), "S\"a&<>\\x22'\""},
    {"<plist><dict><key>&amp;</key><string>&amp;</string></dict></plist>",
     "{\"&\":S\"&\"}"},
    {stringDocument("&bogus;"), "reject"},
    {stringDocument("&amp"), "reject"},
    {stringDocument("&;"), "reject"},
    {stringDocument("&#;"), "reject"},
    {stringDocument("&#x;"), "reject"},
    {stringDocument("&amp x;"), "reject"},
    {stringDocument("&abcdefghijk;"), "reject"},
    {stringDocument("&abcdefghijkl;"), "reject"},
    {stringDocument("&#65;&#x41;&#x4a;&#x4A;"), "S\"AAJJ\""},
    {stringDocument("&#1;&#x1f;"), "S\"\\x01\\x1f\""},
    {stringDocument("&#x7f;&#x80;&#x7ff;&#x800;&#xfffd;&#x10000;&#x10FFFF;"),
     "S\"\\x7f\\xc2\\x80\\xdf\\xbf\\xe0\\xa0\\x80\\xef\\xbf\\xbd"
     "\\xf0\\x90\\x80\\x80\\xf4\\x8f\\xbf\\xbf\""},
    {stringDocument("&#1114111;"), "S\"\\xf4\\x8f\\xbf\\xbf\""},
    {stringDocument("&#xD7FF;&#xE000;"), "S\"\\xed\\x9f\\xbf\\xee\\x80\\x80\""},
    // U+FFFE and U+FFFF are accepted (XML does not allow them).
    {stringDocument("&#xFFFE;&#xFFFF;"),
     "S\"\\xef\\xbf\\xbe\\xef\\xbf\\xbf\""},
    // NUL, the surrogates and what is above U+10FFFF are refused.
    {stringDocument("&#0;"), "reject"},
    {stringDocument("&#xD800;"), "reject"},
    {stringDocument("&#xDFFF;"), "reject"},
    {stringDocument("&#x110000;"), "reject"},
    {stringDocument("&#1114112;"), "reject"},
    // Only digits, a lower case 'x' and hexadecimal digits are allowed.
    {stringDocument("&#X41;"), "reject"},
    {stringDocument("&#-65;"), "reject"},
    {stringDocument("&#+65;"), "reject"},
    {stringDocument("&# 65;"), "reject"},
    {stringDocument("&#\t65;"), "reject"},
    {stringDocument("&#x0x41;"), "reject"},
    // At most 8 digits, leading zeros included, and 11 characters after '&'.
    {stringDocument("&#00000065;"), "S\"A\""},
    {stringDocument("&#000000065;"), "reject"},
    {stringDocument("&#x00000041;"), "S\"A\""},
    {stringDocument("&#x000000041;"), "reject"},
    {stringDocument("&#x0000000041;"), "reject"},
    // In the text of the other elements as well.
    {"<plist><array><integer>&#49;</integer><data>&#89;Q==</data></array>"
     "</plist>",
     "[T2\"1\",T6\"a\"]"},
    {"<plist><array><data><![CDATA[YQ==]]></data></array></plist>",
     "[T6\"a\"]"},
  });
}

TEST("the encoding: the whole document must be UTF-8") {
  checkRows({
    {stringDocument("\xc3\xa9"), "S\"\\xc3\\xa9\""},
    {stringDocument("\xef\xbf\xbe"), "S\"\\xef\\xbf\\xbe\""},
    {stringDocument("\xff"), "reject"},
    {stringDocument("\xc3"), "reject"},
    {stringDocument("\xc0\x80"), "reject"},
    {stringDocument("\xed\xa0\x80"), "reject"},
    {stringDocument("\xf4\x90\x80\x80"), "reject"},
    {stringDocument("<![CDATA[\xff]]>"), "reject"},
    // Everywhere in the document, also where nothing is read.
    {"<plist><string>x</string></plist>\xff", "reject"},
    {"<!-- \xff --><plist><string>x</string></plist>", "reject"},
    {"<plist version=\"\xff\"><string>x</string></plist>", "reject"},
  });
}

TEST("containers: nesting up to 64 levels") {
  for (int levels : {64, 65}) {
    std::string text = "<plist>";

    for (int i = 0; i < levels; ++i)
      text += "<array>";

    for (int i = 0; i < levels; ++i)
      text += "</array>";

    ut::Context context(std::to_string(levels) + " levels of <array>");
    CHECK_EQ(show(text + "</plist>").substr(0, 4),
             levels == 64 ? "[[[[" : "reje");
  }

  // The elements of a container: text and unknown elements are refused.
  checkRows({
    {"<plist><dict>junk<key>a</key><string>x</string></dict></plist>",
     "reject"},
    {"<plist><dict><key>a</key>junk<string>x</string></dict></plist>",
     "reject"},
    {"<plist><array><key>a</key></array></plist>", "reject"},
    {"<plist><array><Array/></array></plist>", "reject"},
    {"<plist><array></dict></array></plist>", "reject"},
    {"<plist><array></array></dict></plist>", "reject"},
    {"<plist><array>", "reject"},
    {"<plist><array><string>x</string>", "reject"},
    {"<plist><array/><array/></plist>", "reject"},
    // A key that repeats stays: the reader keeps every member.
    {"<plist><dict><key>a</key><string>x</string><key>a</key><string>y"
     "</string></dict></plist>",
     "{\"a\":S\"x\",\"a\":S\"y\"}"},
  });
}

TEST("a failed parse resets the value, there is no position") {
  plist::Value value = plist::makeString("before");
  CHECK(!plist::parse("<plist><string>x</string>junk</plist>", value));
  CHECK_EQ(value.type, plist::Value::NONE);
  CHECK(value.string.empty());

  CHECK(plist::parse("<plist><array><string>a</string></array></plist>",
                     value));
  CHECK_EQ(value.type, plist::Value::ARRAY);
  CHECK(!plist::parse("<plist><array><string>a</string>", value));
  CHECK_EQ(value.type, plist::Value::NONE);
  CHECK(value.values.empty());
}
