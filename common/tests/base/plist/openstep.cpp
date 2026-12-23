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

// The OpenStep property list reader (base/plist/openstep.h). The expected
// values follow the format as CoreFoundation's CFPropertyList documents it
// and as Xcode writes project.pbxproj.

#include <string>

#include "common/base/plist/openstep.h"
#include "test-framework/test.h"

namespace {

// A compact text of a value: s"text", d"bytes", (a,b), {k=v;}.
std::string dump(const plist::Value &value) {
  std::string out;

  switch (value.type) {
  case plist::Value::STRING:
    return "s" + ut::quoteBytes(value.string);
  case plist::Value::DATA:
    return "d" + ut::quoteBytes(value.string);
  case plist::Value::ARRAY:
    out = "(";
    for (size_t i = 0; i < value.size(); ++i)
      out += (i ? "," : "") + dump(value.values[i]);
    return out + ")";
  case plist::Value::DICT:
    out = "{";
    for (size_t i = 0; i < value.size(); ++i)
      out += value.keys[i] + "=" + dump(value.values[i]) + ";";
    return out + "}";
  default:
    return "?";
  }
}

std::string parsed(const std::string &text) {
  plist::Value value;
  std::string error;

  if (!plist::parseOpenStep(text, value, error))
    return "error: " + error;

  return dump(value);
}

} // unnamed namespace

TEST("a dictionary as Xcode writes project.pbxproj") {
  CHECK_EQ(parsed("// !$*UTF8*$!\n"
                  "{\n"
                  "\tarchiveVersion = 1;\n"
                  "\tclasses = {\n\t};\n"
                  "\tobjectVersion = 77;\n"
                  "\tobjects = {\n\n"
                  "/* Begin PBXProject section */\n"
                  "\t\t0123456789ABCDEF01234567 /* Project object */ = {\n"
                  "\t\t\tisa = PBXProject;\n"
                  "\t\t\ttargets = (\n"
                  "\t\t\t\tAAAAAAAAAAAAAAAAAAAAAAAA /* tool */,\n"
                  "\t\t\t);\n"
                  "\t\t};\n"
                  "/* End PBXProject section */\n"
                  "\t};\n"
                  "\trootObject = 0123456789ABCDEF01234567;\n"
                  "}\n"),
           "{archiveVersion=s\"1\";classes={};objectVersion=s\"77\";"
           "objects={0123456789ABCDEF01234567={isa=s\"PBXProject\";"
           "targets=(s\"AAAAAAAAAAAAAAAAAAAAAAAA\");};};"
           "rootObject=s\"0123456789ABCDEF01234567\";}");
}

TEST("unquoted strings take letters, digits and _ $ / : . -") {
  CHECK_EQ(parsed("{ a = $SRCROOT/x_y:z.c-1; }"),
           "{a=s\"$SRCROOT/x_y:z.c-1\";}");
  CHECK_EQ(parsed("{ a = $(SRCROOT); }"), "error: line 1: expected ';'");
  CHECK_EQ(parsed("{ path = /usr/lib/libz.1.dylib; v = -1.5; }"),
           "{path=s\"/usr/lib/libz.1.dylib\";v=s\"-1.5\";}");
  CHECK_EQ(parsed("{ a = b+c; }"), "error: line 1: expected ';'");
}

TEST("quoted strings") {
  CHECK_EQ(parsed("{ \"a b\" = \"$(SRCROOT)/x\"; c = 'it''s'; }"),
           "error: line 1: expected ';'");
  CHECK_EQ(parsed("{ \"a b\" = \"$(SRCROOT)/x\"; c = 'say \"hi\"'; }"),
           "{a b=s\"$(SRCROOT)/x\";c=s\"say \\x22hi\\x22\";}");
  CHECK_EQ(parsed("{ a = \"\"; }"), "{a=s\"\";}");
  CHECK_EQ(parsed("{ a = \"\xc3\xa4 // not /* a comment */\"; }"),
           "{a=s\"\\xc3\\xa4 // not /* a comment */\";}");
}

TEST("escapes in quoted strings") {
  CHECK_EQ(parsed("\"\\a\\b\\f\\n\\r\\t\\v\\\"\\'\\\\\""),
           "s\"\\x07\\x08\\x0c\\x0a\\x0d\\x09\\x0b\\x22'\\x5c\"");
  CHECK_EQ(parsed("\"a\\\nb\""), "s\"a\\x0ab\"");
  CHECK_EQ(parsed("\"\\101\\0627\\7\""), "s\"A27\\x07\"");
  CHECK_EQ(parsed("\"\\U00e4\\U20AC\""), "s\"\\xc3\\xa4\\xe2\\x82\\xac\"");
  CHECK_EQ(parsed("\"\\U41x\""), "s\"Ax\"");
  CHECK_EQ(parsed("\"\\Ud83d\\Ude00\""), "s\"\\xf0\\x9f\\x98\\x80\"");
  CHECK_EQ(parsed("\"\\Ud83d\""),
           "error: line 1: unpaired surrogate in a \\U escape");
  CHECK_EQ(parsed("\"\\Ude00\""),
           "error: line 1: unpaired surrogate in a \\U escape");
  CHECK_EQ(parsed("\"\\200\""), "error: line 1: octal escape above \\177");
  CHECK_EQ(parsed("\"\\q\""), "s\"q\"");
}

TEST("data") {
  CHECK_EQ(parsed("<0fbd 77>"), "d\"\\x0f\\xbdw\"");
  CHECK_EQ(parsed("<>"), "d\"\"");
  CHECK_EQ(parsed("< 0F\nBD >"), "d\"\\x0f\\xbd\"");
  CHECK_EQ(parsed("<0fb>"), "error: line 1: invalid data");
  CHECK_EQ(parsed("<0g>"), "error: line 1: invalid data");
  CHECK_EQ(parsed("<0f"), "error: line 1: unterminated data");
}

TEST("arrays with and without a comma after the last element") {
  CHECK_EQ(parsed("(a, b, )"), "(s\"a\",s\"b\")");
  CHECK_EQ(parsed("(a, b)"), "(s\"a\",s\"b\")");
  CHECK_EQ(parsed("()"), "()");
  CHECK_EQ(parsed("( (), {} , <00>)"), "((),{},d\"\\x00\")");
  CHECK_EQ(parsed("(a,,)"), "error: line 1: unexpected character ','");
  CHECK_EQ(parsed("(,)"), "error: line 1: unexpected character ','");
  CHECK_EQ(parsed("(a b)"), "error: line 1: expected ','");
}

TEST("dictionaries keep their keys in file order and repeated keys") {
  plist::Value value;
  std::string error;
  REQUIRE(plist::parseOpenStep("{ b = 1; a = 2; b = 3; }", value, error));
  CHECK_EQ(dump(value), "{b=s\"1\";a=s\"2\";b=s\"3\";}");
  CHECK_EQ(value["b"].string, "3");
}

TEST("a key without a value") {
  CHECK_EQ(parsed("{ a; \"b c\"; }"), "{a=s\"a\";b c=s\"b c\";}");
}

// As builtin-copyStrings of Xcode reads these texts.
TEST("the text of a .strings file") {
  const char *const texts[][2] = {
      {"", "{}"},
      {"// comment\n", "{}"},
      {"\"a\" = \"b\";\n/* x */ c = d;\n", "{a=s\"b\";c=s\"d\";}"},
      {"a = b;\nc;\n", "{a=s\"b\";c=s\"c\";}"},
      {"\"a\" = {b = c;};", "{a={b=s\"c\";};}"},
      {"{ a = b; }", "{a=s\"b\";}"},
      {"nonsense", "s\"nonsense\""},
  };
  plist::Value value;
  std::string error;

  for (const auto &text : texts) {
    REQUIRE(plist::parseStrings(text[0], value, error));
    CHECK_EQ(dump(value), text[1]);
  }

  CHECK(!plist::parseStrings("\"a\" = ", value, error));
  CHECK_EQ(error, "line 1: expected a value before the end");
  CHECK(!plist::parseStrings("\"", value, error));
}

TEST("comments") {
  CHECK_EQ(parsed("/* x */ { // y\n a /* k */ = /* v */ b; } // end"),
           "{a=s\"b\";}");
  CHECK_EQ(parsed("{ a = b; } /* open"),
           "error: line 1: unterminated comment");
}

TEST("errors name the line") {
  CHECK_EQ(parsed("{\n  a = b;\n  c = d\n}\n"), "error: line 4: expected ';'");
  CHECK_EQ(parsed("{\n  a = b;\n"),
           "error: line 3: expected '}' before the end");
  CHECK_EQ(parsed("{ a b; }"), "error: line 1: expected '='");
  CHECK_EQ(parsed("{ a = ; }"), "error: line 1: unexpected character ';'");
  CHECK_EQ(parsed("{ a = \"b; }"), "error: line 1: unterminated string");
  CHECK_EQ(parsed(""), "error: line 1: expected a value before the end");
  CHECK_EQ(parsed("{} {}"), "error: line 1: unexpected text after the value");
  CHECK_EQ(parsed("{ a = (b; }"), "error: line 1: expected ','");
}

TEST("a failed parse leaves no value") {
  plist::Value value = plist::makeString("x");
  std::string error;
  CHECK(!plist::parseOpenStep("{ a = ", value, error));
  CHECK_EQ(value.type, plist::Value::NONE);
  CHECK(!error.empty());
}

TEST("values nested 64 levels deep") {
  CHECK_EQ(parsed(std::string(64, '(') + std::string(64, ')')).size(), 128u);
  CHECK_EQ(parsed(std::string(65, '(') + std::string(65, ')')),
           "error: line 1: values are nested too deeply");
}
