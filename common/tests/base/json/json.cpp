/***********************************************************************
 *  OSXCross Compiler Wrapper                                          *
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

// JSON (base/json/json.h). The tests of the reader and their fixtures
// (tests/scripts/fixtures/json_cases.py) come from the OSXCross compiler
// wrapper. The expected layout and key order of the output are those of
// Apple's xcodebuild 26.6 (-list -json, -showBuildSettings -json).

#include <algorithm>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string canonical(const json::Value &value) {
  switch (value.type) {
  case json::Value::NONE:
    return "null";
  case json::Value::BOOLEAN:
    return value.boolean ? "true" : "false";
  case json::Value::NUMBER:
    return "N" + value.string;
  case json::Value::STRING:
    return ut::quoteBytes(value.string);
  case json::Value::ARRAY: {
    std::string out = "[";

    for (size_t i = 0; i < value.values.size(); ++i)
      out += (i ? "," : "") + canonical(value.values[i]);

    return out + "]";
  }
  case json::Value::OBJECT: {
    std::string out = "{";

    for (size_t i = 0; i < value.values.size(); ++i)
      out += (i ? "," : "") + ut::quoteBytes(value.keys[i]) + ":" +
             canonical(value.values[i]);

    return out + "}";
  }
  }

  return "?";
}

// The result of parsing text: the canonical text, or "reject".
std::string parseToText(const std::string &text) {
  json::Value value;

  if (!json::parse(text, value))
    return "reject";

  return canonical(value);
}

bool parses(const std::string &text, json::Value &value) {
  return json::parse(text, value);
}

} // unnamed namespace

//
// The documents in data/json/cases
//

namespace {

void checkCases(const std::string &prefix) {
  const std::string dir = ut::dataDir() + "/json/cases";
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(dir, names));
  int count = 0;

  for (const std::string &name : names) {
    if (!util::endsWith(name, ".json") || !util::startsWith(name, prefix))
      continue;

    const std::string base = name.substr(0, name.size() - 5);
    std::string document, expected;
    REQUIRE(ut::readFile(dir + "/" + name, document));
    REQUIRE(ut::readFile(dir + "/" + base + ".expected", expected));

    while (!expected.empty() && expected.back() == '\n')
      expected.pop_back();

    // The name of the case says which file it is.
    const std::string actual = parseToText(document);

    if (actual != expected)
      ut::fail(__FILE__, __LINE__,
               "case " + base + ":\n    expected: " + expected.substr(0, 200) +
                   "\n    actual:   " + actual.substr(0, 200));

    ++count;
  }

  // Make sure that the fixtures were found.
  CHECK(count > 10);
}

} // unnamed namespace

TEST("valid documents give the value Python reads") {
  checkCases("valid-");
}

TEST("invalid documents are rejected") { checkCases("invalid-"); }

//
// Values
//

TEST("types of the values") {
  json::Value value;
  REQUIRE(parses("[null, true, false, 1, \"s\", [], {}]", value));
  REQUIRE(value.isArray());
  REQUIRE(value.size() == 7);
  CHECK_EQ(value[0].type, json::Value::NONE);
  CHECK_EQ(value[1].type, json::Value::BOOLEAN);
  CHECK(value[1].boolean);
  CHECK_EQ(value[2].type, json::Value::BOOLEAN);
  CHECK(!value[2].boolean);
  CHECK_EQ(value[3].type, json::Value::NUMBER);
  CHECK_EQ(value[3].string, "1");
  CHECK(value[4].isString());
  CHECK_EQ(value[4].string, "s");
  CHECK(value[5].isArray());
  CHECK_EQ(value[5].size(), 0);
  CHECK(value[6].isObject());
  CHECK_EQ(value[6].size(), 0);
}

TEST("numbers are kept as written") {
  json::Value value;
  REQUIRE(parses("[1E+2, -0, 0.10, 1e-0, 12345678901234567890123]", value));
  CHECK_EQ(value[0].string, "1E+2");
  CHECK_EQ(value[1].string, "-0");
  CHECK_EQ(value[2].string, "0.10");
  CHECK_EQ(value[3].string, "1e-0");
  CHECK_EQ(value[4].string, "12345678901234567890123");
}

TEST("a string is UTF-8") {
  json::Value value;
  REQUIRE(parses("\"\\u00e9\\u20ac\\ud83d\\ude00\"", value));
  CHECK_EQ(value.string, "\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80");
}

TEST("a string may contain NUL through an escape") {
  json::Value value;
  REQUIRE(parses("\"a\\u0000b\"", value));
  CHECK_EQ(value.string, std::string("a\0b", 3));
}

//
// Lookup
//

TEST("operator[] finds members and elements") {
  json::Value root;
  REQUIRE(parses("{\"a\": {\"b\": [10, 20, {\"c\": \"deep\"}]}, \"d\": 1}",
                 root));
  CHECK_EQ(root["a"]["b"][0].string, "10");
  CHECK_EQ(root["a"]["b"][1].string, "20");
  CHECK_EQ(root["a"]["b"][2]["c"].string, "deep");
  CHECK_EQ(root["d"].string, "1");
  CHECK_EQ(root.size(), 2);
  CHECK_EQ(root["a"]["b"].size(), 3);
}

TEST("a lookup that fails gives an empty value") {
  json::Value root;
  REQUIRE(parses("{\"a\": [1], \"s\": \"text\"}", root));

  CHECK_EQ(root["missing"].type, json::Value::NONE);
  CHECK_EQ(root["missing"]["deeper"]["still"][3].type, json::Value::NONE);
  CHECK_EQ(root["a"][1].type, json::Value::NONE);
  CHECK_EQ(root["a"][-1].type, json::Value::NONE);
  CHECK_EQ(root["a"][1000000].type, json::Value::NONE);
  // An index into an object, a key into an array, both into a string.
  CHECK_EQ(root[0].type, json::Value::NONE);
  CHECK_EQ(root["a"]["x"].type, json::Value::NONE);
  CHECK_EQ(root["s"][0].type, json::Value::NONE);
  CHECK_EQ(root["s"]["x"].type, json::Value::NONE);
  CHECK_EQ(root["s"].size(), 0);
  CHECK(!root["missing"].isString());
  CHECK(!root["missing"].isObject());
  CHECK(!root["missing"].isArray());
  CHECK_EQ(root["missing"].string, "");
}

TEST("the last of repeated keys counts") {
  json::Value root;
  REQUIRE(parses("{\"a\": 1, \"b\": 2, \"a\": 3}", root));
  CHECK_EQ(root["a"].string, "3");
  CHECK_EQ(root["b"].string, "2");
  // All members stay, in file order.
  REQUIRE(root.keys.size() == 3);
  CHECK_EQ(root.keys[0], "a");
  CHECK_EQ(root.keys[1], "b");
  CHECK_EQ(root.keys[2], "a");
  CHECK_EQ(root.values[0].string, "1");
}

TEST("keys are compared as bytes") {
  json::Value root;
  REQUIRE(parses("{\"A\": 1, \"\\u00e9\": 2, \"\": 3}", root));
  CHECK_EQ(root["a"].type, json::Value::NONE);
  CHECK_EQ(root["A"].string, "1");
  CHECK_EQ(root["\xc3\xa9"].string, "2");
  CHECK_EQ(root[""].string, "3");
}

//
// parse()
//

TEST("a failed parse resets the value") {
  json::Value value;
  REQUIRE(parses("{\"a\": [1, 2]}", value));
  REQUIRE(value.isObject());

  CHECK(!parses("[1, 2", value));
  CHECK_EQ(value.type, json::Value::NONE);
  CHECK_EQ(value.size(), 0);
  CHECK(value.keys.empty());
  CHECK(value.string.empty());
}

TEST("a second parse replaces the value") {
  json::Value value;
  REQUIRE(parses("{\"a\": 1}", value));
  REQUIRE(parses("[true]", value));
  CHECK(value.isArray());
  CHECK(value.keys.empty());
  CHECK_EQ(value.size(), 1);
}

TEST("null at the top level is a successful parse") {
  json::Value value;
  value.type = json::Value::STRING;
  value.string = "old";
  CHECK(parses("null", value));
  CHECK_EQ(value.type, json::Value::NONE);
}

TEST("depth limit counts arrays and objects together") {
  std::string text;

  for (int i = 0; i < 64; ++i)
    text += (i % 2) ? "{\"a\":" : "[";

  text += "1";

  for (int i = 63; i >= 0; --i)
    text += (i % 2) ? "}" : "]";

  json::Value value;
  CHECK(parses(text, value));

  text = "[" + text + "]";
  CHECK(!parses(text, value));
}

TEST("a document of 200000 elements") {
  std::string text = "[";

  for (int i = 0; i < 200000; ++i)
    text += i ? ",1" : "1";

  text += "]";
  json::Value value;
  REQUIRE(parses(text, value));
  CHECK_EQ(value.size(), 200000);
}

TEST("a limit for the number of values") {
  const struct {
    const char *text;
    size_t count;
  } cases[] = {
      {"0", 1},
      {"[]", 1},
      {"[0, 0, 0]", 4},
      {"{\"a\": [true, null], \"b\": {\"c\": \"d\"}}", 6},
  };

  for (const auto &test : cases) {
    ut::Context context(test.text);
    json::Value value;
    CHECK(json::parse(test.text, value, test.count));
    CHECK(!json::parse(test.text, value, test.count - 1));
    CHECK_EQ(value.type, json::Value::NONE);
  }
}

TEST("input that stops in the middle of every construct") {
  const std::string document =
      "{\"k\": [1, -2.5e3, true, false, null, \"s\\u00e9\\n\"], \"o\": {}}";
  json::Value value;
  REQUIRE(parses(document, value));

  // Every proper prefix is incomplete: the closing brace is the last
  // character.
  for (size_t length = 0; length < document.size(); ++length) {
    json::Value prefix;

    if (parses(document.substr(0, length), prefix))
      ut::fail(__FILE__, __LINE__,
               "accepted the prefix " + ut::quote(document.substr(0, length)));
  }
}

TEST("a single changed byte never crashes the reader") {
  const std::string document =
      "{\"k\": [1, -2.5e3, true, false, null, \"s\\u00e9\\n\"], \"o\": {}}";

  for (size_t i = 0; i < document.size(); ++i) {
    for (int byte = 0; byte < 256; byte += 5) {
      std::string changed = document;
      changed[i] = static_cast<char>(byte);
      json::Value value;
      parses(changed, value);
    }
  }
}

//
// Output
//

namespace {

plist::Value strings(const std::vector<std::string> &items) {
  plist::Value array = plist::makeArray();

  for (const std::string &item : items)
    array.append(plist::makeString(item));

  return array;
}

} // unnamed namespace

TEST("the layout of -list -json") {
  plist::Value project = plist::makeDict();
  project.set("name", plist::makeString("tool"));
  project.set("targets", strings({"tool"}));
  project.set("schemes", strings({"tool"}));
  project.set("configurations", strings({"Debug", "Release"}));
  plist::Value root = plist::makeDict();
  root.set("project", project);

  CHECK_EQ(json::write(root),
           "{\n"
           "  \"project\" : {\n"
           "    \"configurations\" : [\n"
           "      \"Debug\",\n"
           "      \"Release\"\n"
           "    ],\n"
           "    \"name\" : \"tool\",\n"
           "    \"schemes\" : [\n"
           "      \"tool\"\n"
           "    ],\n"
           "    \"targets\" : [\n"
           "      \"tool\"\n"
           "    ]\n"
           "  }\n"
           "}\n");
}

// The keys of -showBuildSettings -json come in this order.
TEST("the order of keys") {
  const std::vector<std::string> measured = {
      "__DIAGNOSE_DEPRECATED_ARCHS",
      "__ORIGINAL_SDK_DEFINED_LLVM_TARGET_TRIPLE_SYS",
      "_BOOL_",
      "_BOOL_NO",
      "_IS_EMPTY_",
      "ACTION",
      "APPLY_RULES_IN_COPY_HEADERS",
      "arch",
      "ARCHS",
      "ARCHS_BASE",
      "GCC_WARN_64_TO_32_BIT_CONVERSION",
      "GCC3_VERSION",
      "GENERATE_INFOPLIST_FILE",
      "USER_LIBRARY_DIR",
      "VALID_ARCHS",
      "VALIDATE_DEVELOPMENT_ASSET_PATHS",
      "VALIDATE_PRODUCT",
      "variant",
      "VERBOSE_PBXCP",
  };
  std::vector<std::string> keys = measured;
  std::reverse(keys.begin(), keys.end());
  std::sort(keys.begin(), keys.end(), json::compareKeys);
  CHECK_EQ(keys.size(), measured.size());

  for (size_t i = 0; i < keys.size(); ++i)
    CHECK_EQ(keys[i], measured[i]);
}

TEST("strings, numbers, booleans and empty containers") {
  plist::Value root = plist::makeArray();
  root.append(plist::makeString("/a/b \"q\" \\ \n\t\x01 \xc3\xa4"));
  root.append(plist::makeInteger(-3));
  root.append(plist::makeBoolean(true));
  root.append(plist::makeArray());
  root.append(plist::makeDict());
  root.append(plist::Value());

  CHECK_EQ(json::write(root),
           "[\n"
           "  \"/a/b \\\"q\\\" \\\\ \\n\\t\\u0001 \xc3\xa4\",\n"
           "  -3,\n"
           "  true,\n"
           "  [\n\n  ],\n"
           "  {\n\n  },\n"
           "  null\n"
           "]\n");
}

// The expected texts are those of json.dumps() of Python, with
// separators=(",", ":"), and with indent=2 and ensure_ascii=False.
TEST("compact output keeps the order of the members") {
  plist::Value list = plist::makeArray();
  list.append(plist::makeInteger(-1));
  list.append(plist::makeBoolean(true));
  list.append(plist::makeDict());
  plist::Value root = plist::makeDict();
  root.set("z", plist::makeString("a \"b\"\n"));
  root.set("a", list);
  root.set("e", plist::makeArray());
  CHECK_EQ(json::writeCompact(root),
           "{\"z\":\"a \\\"b\\\"\\n\",\"a\":[-1,true,{}],\"e\":[]}");
}

namespace {

// Keys in descending byte order.
bool greaterKey(const std::string &a, const std::string &b) { return b < a; }

std::string writeWith(const plist::Value &value,
                      const json::WriteOptions &options) {
  std::string text;
  REQUIRE(json::write(value, options, text));
  return text;
}

} // unnamed namespace

TEST("options of write()") {
  plist::Value inner = plist::makeDict();
  inner.set("a/", plist::makeString("/b"));
  inner.set("c", plist::Value());
  plist::Value root = plist::makeArray();
  root.append(inner);
  root.append(plist::makeArray());

  json::WriteOptions options;
  options.escapeSlash = true;
  options.lessKey = greaterKey;
  CHECK_EQ(writeWith(root, options), "[\n"
                                     "  {\n"
                                     "    \"c\" : null,\n"
                                     "    \"a\\/\" : \"\\/b\"\n"
                                     "  },\n"
                                     "  [\n\n  ]\n"
                                     "]");

  // Without the readable layout, the members keep their order.
  options.readable = false;
  CHECK_EQ(writeWith(root, options),
           "[{\"a\\/\":\"\\/b\",\"c\":null},[]]");
}

TEST("strict output takes only what JSON can hold") {
  plist::Value real;
  real.type = plist::Value::REAL;
  real.string = "0.1";
  json::WriteOptions options;
  CHECK_EQ(writeWith(real, options), "0.1");
  options.strict = true;
  // "%.17g" % 0.1 in Python.
  CHECK_EQ(writeWith(real, options), "0.10000000000000001");
  CHECK_EQ(writeWith(plist::Value(), options), "null");

  std::vector<plist::Value> refused;
  for (const char *text : {"inf", "-inf", "nan"}) {
    real.string = text;
    refused.push_back(real);
  }

  for (const plist::Value::Type type :
       {plist::Value::DATA, plist::Value::DATE, plist::Value::UID}) {
    plist::Value value;
    value.type = type;
    value.string = "1";
    refused.push_back(value);
  }

  for (const plist::Value &value : refused) {
    plist::Value root = plist::makeArray();
    root.append(value);
    std::string text = "kept";
    CHECK(!json::write(root, options, text));
    CHECK_EQ(text, "kept");
  }
}

TEST("format() keeps what the reader found") {
  json::Value value;
  REQUIRE(json::parse("{\"z\":[1e3,null,{\"b\":\"\\u00e9/\"}],\"a\":{},"
                      "\"c\":[],\"a\":false}",
                      value));
  CHECK_EQ(json::format(value), "{\n"
                                "  \"z\": [\n"
                                "    1e3,\n"
                                "    null,\n"
                                "    {\n"
                                "      \"b\": \"\xc3\xa9/\"\n"
                                "    }\n"
                                "  ],\n"
                                "  \"a\": {},\n"
                                "  \"c\": [],\n"
                                "  \"a\": false\n"
                                "}");
}

TEST("parse says why it failed") {
  json::Value value;
  json::ParseError error = json::PARSE_OK;
  CHECK(json::parse("[1,2]", value, 3, &error));
  CHECK_EQ(error, json::PARSE_OK);
  CHECK(!json::parse("[1,2]", value, 2, &error));
  CHECK_EQ(error, json::PARSE_TOO_MANY_VALUES);
  CHECK(!json::parse(std::string(65, '[') + std::string(65, ']'), value,
                     SIZE_MAX, &error));
  CHECK_EQ(error, json::PARSE_TOO_DEEP);
  CHECK(!json::parse("[1,", value, 9, &error));
  CHECK_EQ(error, json::PARSE_INVALID);
}
