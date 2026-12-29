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

// The property list reader and writer (common/base/plist/plist.h). The tests of
// the reader come from the OSXCross compiler wrapper.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <dirent.h>

#include "common/base/plist/plist.h"
#include "common/base/util/text.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// The names of the entries of a directory, without "." and "..".
std::vector<std::string> listFiles(const std::string &dir) {
  std::vector<std::string> names;
  DIR *handle = opendir(dir.c_str());

  if (!handle)
    return names;

  while (const dirent *entry = readdir(handle)) {
    const std::string name = entry->d_name;

    if (name != "." && name != "..")
      names.push_back(name);
  }

  closedir(handle);
  return names;
}

std::string canonical(const plist::Value &value) {
  switch (value.type) {
  case plist::Value::NONE:
    return "none";
  case plist::Value::BOOLEAN:
    return value.boolean ? "T" : "F";
  case plist::Value::INTEGER:
    return "I" + value.string;
  case plist::Value::REAL:
    return "R" + value.string;
  case plist::Value::DATE:
    return "D" + value.string;
  case plist::Value::UID:
    return "U" + value.string;
  case plist::Value::DATA:
    return "X" + ut::quoteBytes(value.string);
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
  }

  return "?";
}

// The result of parsing data: the canonical text, or "reject".
std::string parseToText(const std::string &data) {
  plist::Value value;

  if (!plist::parse(data, value))
    return "reject";

  return canonical(value);
}

bool parses(const std::string &data, plist::Value &value) {
  return plist::parse(data, value);
}

std::string xmlDocument(const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">" +
         body + "</plist>\n";
}

// The documents in data/plist/cases that known bugs affect, with the reason.
// Each of them has a test of its own (TEST_XFAIL); the loops skip them.
struct KnownIssue {
  const char *name;
  const char *issue;
};

const KnownIssue KnownIssues[] = {
  {"invalid-xml-invalid-utf8", "NEW: bytes that are not UTF-8 in XML"},
  {"invalid-xml-truncated-utf8", "NEW: bytes that are not UTF-8 in XML"},
  {"invalid-bin-depth-empty-array-65", "NEW: depth limit of binary lists"},
};

bool isKnownIssue(const std::string &name) {
  for (const KnownIssue &issue : KnownIssues) {
    if (name == issue.name)
      return true;
  }

  return false;
}

// Parses one document of data/plist/cases and compares it with the file
// with the expected result. Returns true if they agree.
bool checkCase(const std::string &name) {
  const std::string dir = ut::dataDir() + "/plist/cases/";
  std::string document, expected;

  if (!ut::readFile(dir + name + ".plist", document) ||
      !ut::readFile(dir + name + ".expected", expected)) {
    ut::fail(__FILE__, __LINE__, "case " + name + ": no files");
    return false;
  }

  while (!expected.empty() && expected.back() == '\n')
    expected.pop_back();

  const std::string actual = parseToText(document);

  if (actual == expected)
    return true;

  ut::fail(__FILE__, __LINE__,
           "case " + name + ":\n    expected: " + expected.substr(0, 300) +
               "\n    actual:   " + actual.substr(0, 300));
  return false;
}

// Checks all documents whose name starts with prefix, except those of the known
// issues and those that start with exclude.
void checkCases(const std::string &prefix, const char *exclude = nullptr) {
  const std::string dir = ut::dataDir() + "/plist/cases";
  std::vector<std::string> names = listFiles(dir);
  std::sort(names.begin(), names.end());
  int count = 0;

  for (const std::string &name : names) {
    if (!util::endsWith(name, ".plist") || !util::startsWith(name, prefix) ||
        (exclude && !name.compare(0, strlen(exclude), exclude)))
      continue;

    const std::string base = name.substr(0, name.size() - 6);

    if (isKnownIssue(base))
      continue;

    checkCase(base);
    ++count;
  }

  CHECK(count > 10);
}

} // unnamed namespace

//
// The documents in data/plist/cases
//

TEST("XML documents give the value plistlib reads") {
  checkCases("xml-");
}

TEST("binary documents give the value plistlib reads") {
  checkCases("bin-");
}

TEST("invalid XML documents are rejected") {
  checkCases("invalid-xml-");
}

TEST("invalid binary documents are rejected") {
  checkCases("invalid-bin-");
}

//
// Known bugs
//

// "XML input is expected to be UTF-8" (plist.h), but a string with bytes
// that are not UTF-8 comes out as it is. plistlib rejects such a document,
// and so does CoreFoundation ("Unable to convert string to correct
// encoding", plutil of macOS 26).
TEST("XML text that is not UTF-8 is rejected") {
  checkCase("invalid-xml-invalid-utf8");
  checkCase("invalid-xml-truncated-utf8");
}

// 64 nested arrays are accepted in both formats, and 65 in neither, but a
// binary list with 65 nested arrays is accepted if the innermost one is
// empty: the limit counts the values inside the arrays and not the arrays.
TEST("the depth limit is the same in both formats") {
  checkCase("invalid-bin-depth-empty-array-65");
}

//
// Limits and strictness
//

// A binary list can refer to one object many times, and the parsed tree
// holds a copy for each reference. A list of a few hundred kilobytes can
// stand for gigabytes. The reader must stop at its budget before it
// allocates, so each of these returns quickly (a child process ends it
// after five seconds otherwise).
// Equal strings are written once, so a list of many of them is small. The
// budget must still allow the values that the reader makes of it.
TEST("a written list of many equal strings is read back") {
  plist::Value list;
  list.type = plist::Value::ARRAY;
  plist::Value text;
  text.type = plist::Value::STRING;
  text.string.assign(64, 'x');
  list.values.assign(32000, text);
  const std::string binary = plist::writeBinary(list);
  plist::Value read;
  REQUIRE(plist::parse(binary, read));
  CHECK_EQ(read.values.size(), list.values.size());
}

TEST("the memory budget is checked before allocating") {
  const char *const names[] = {
    "invalid-bin-expansion-array-of-big-string",
    "invalid-bin-expansion-array-of-big-data",
    "invalid-bin-expansion-array-of-big-utf16",
    "invalid-bin-expansion-billion-laughs",
    "invalid-bin-expansion-dict-keys",
    "invalid-bin-array-count-2-48",
    "invalid-bin-array-count-2-63",
    "invalid-bin-array-count-uint64-max",
    "invalid-bin-dict-count-2-48",
    "invalid-bin-dict-count-2-62",
    "invalid-bin-dict-count-2-63",
    "invalid-bin-set-count-2-48",
    "invalid-bin-data-count-2-48",
    "invalid-bin-string-count-2-48",
    "invalid-bin-utf16-count-2-48",
    "invalid-bin-utf16-count-2-63",
  };

  for (const char *name : names) {
    EXPECT_EXIT(0, "") {
      CHECK(checkCase(name));
    };
  }

  // Within the budget, shared objects are accepted and give the expected
  // result.
  CHECK(checkCase("bin-expansion-small"));
  CHECK(checkCase("bin-expansion-refs-to-medium-string"));
  CHECK(checkCase("bin-shared-object-is-copied"));
  CHECK(checkCase("bin-shared-container"));
}

// The integers of both formats go from -2^63 to 2^64 - 1. A binary integer
// of 16 bytes holds the numbers from 2^63 on, and 8 bytes are signed.
TEST("integers from INT64_MIN to UINT64_MAX in both formats") {
  CHECK(checkCase("bin-py-int-uint64-max"));
  CHECK(checkCase("bin-py-int-2-63"));
  CHECK(checkCase("bin-py-int-int64-min"));
  CHECK(checkCase("bin-py-int-int64-max"));
  CHECK(checkCase("bin-int-16-byte-uint64-max"));
  CHECK(checkCase("bin-int-16-byte-2-63"));
  CHECK(checkCase("bin-int-16-byte-minus-one"));
  CHECK(checkCase("bin-int-16-byte-int64-min"));
  CHECK(checkCase("bin-int-8-byte-uint64-max-is-signed"));
  CHECK(checkCase("invalid-bin-int-16-byte-2-64"));
  CHECK(checkCase("invalid-bin-int-16-byte-high-bit"));
  CHECK(checkCase("invalid-bin-int-16-byte-below-int64-min"));

  CHECK(checkCase("xml-integer-uint64-max"));
  CHECK(checkCase("xml-integer-int64-min"));
  CHECK(checkCase("invalid-xml-integer-above-uint64"));
  CHECK(checkCase("invalid-xml-integer-below-int64"));
}

// XML is read strictly: an end tag has nothing after its name, character
// references are valid ones, and base64 has no characters from outside its
// alphabet, no data after the padding and no group of one character.
TEST("strict XML and base64") {
  CHECK(checkCase("invalid-xml-string-end-with-junk"));
  CHECK(checkCase("invalid-xml-string-end-with-attribute"));
  CHECK(checkCase("invalid-xml-entity-numeric-upper-x"));
  CHECK(checkCase("invalid-xml-entity-numeric-nul"));
  CHECK(checkCase("invalid-xml-entity-numeric-surrogate-low"));
  CHECK(checkCase("invalid-xml-entity-numeric-above-unicode"));

  const char *const rejected[] = {
    "Q", "QUJDQ", "QQ=", "QQ===", "====", "=QQ=", "QUJD=", "QQ==QQ==",
    "QQ=A", "QQ-_", "QQ!!", "QU!JD", "QU=JD"
  };

  for (const char *text : rejected) {
    ut::Context context("base64 " + ut::quote(text));
    plist::Value value;
    CHECK(!parses(xmlDocument(std::string("<data>") + text + "</data>"),
                  value));
  }

  const struct {
    const char *text;
    const char *bytes;
  } accepted[] = {
    {"", ""}, {"QQ==", "A"}, {"QUI=", "AB"}, {"QUJD", "ABC"},
    {"QUI", "AB"}, {"QQ", "A"}, {" Q U\nJ\tD ", "ABC"}, {"QQ = =", "A"}
  };

  for (const auto &entry : accepted) {
    plist::Value value;
    REQUIRE(parses(xmlDocument(std::string("<data>") + entry.text +
                               "</data>"),
                   value));
    CHECK_EQ(value.type, plist::Value::DATA);
    CHECK_EQ(value.string, entry.bytes);
  }
}

//
// Values
//

TEST("types of the values of an XML list") {
  plist::Value value;
  REQUIRE(parses(xmlDocument("<array><string>s</string><integer>7</integer>"
                             "<real>1.5</real><true/><false/>"
                             "<date>2001-01-01T00:00:00Z</date>"
                             "<data>QQ==</data><array/><dict/></array>"),
                 value));
  REQUIRE(value.isArray());
  REQUIRE(value.size() == 9);
  CHECK_EQ(value[0].type, plist::Value::STRING);
  CHECK_EQ(value[1].type, plist::Value::INTEGER);
  CHECK_EQ(value[2].type, plist::Value::REAL);
  CHECK_EQ(value[3].type, plist::Value::BOOLEAN);
  CHECK(value[3].boolean);
  CHECK_EQ(value[4].type, plist::Value::BOOLEAN);
  CHECK(!value[4].boolean);
  CHECK_EQ(value[5].type, plist::Value::DATE);
  CHECK_EQ(value[6].type, plist::Value::DATA);
  CHECK(value[7].isArray());
  CHECK(value[8].isDict());
}

TEST("operator[] finds members and elements") {
  plist::Value root;
  REQUIRE(parses(xmlDocument(
                     "<dict><key>a</key><dict><key>b</key><array>"
                     "<string>x</string><dict><key>c</key><string>deep"
                     "</string></dict></array></dict><key>d</key>"
                     "<integer>1</integer></dict>"),
                 root));
  CHECK_EQ(root["a"]["b"][0].string, "x");
  CHECK_EQ(root["a"]["b"][1]["c"].string, "deep");
  CHECK_EQ(root["d"].string, "1");
  CHECK_EQ(root.size(), 2);
}

TEST("a lookup that fails gives an empty value") {
  plist::Value root;
  REQUIRE(parses(xmlDocument("<dict><key>a</key><array><true/></array>"
                             "<key>s</key><string>t</string></dict>"),
                 root));
  CHECK_EQ(root["missing"].type, plist::Value::NONE);
  CHECK_EQ(root["missing"]["x"][2].type, plist::Value::NONE);
  CHECK_EQ(root["a"][1].type, plist::Value::NONE);
  CHECK_EQ(root["a"][-1].type, plist::Value::NONE);
  CHECK_EQ(root["a"]["x"].type, plist::Value::NONE);
  CHECK_EQ(root["s"][0].type, plist::Value::NONE);
  CHECK_EQ(root["s"]["x"].type, plist::Value::NONE);
  CHECK_EQ(root[0].type, plist::Value::NONE);
  CHECK(!root["missing"].isString());
  CHECK(!root["missing"].isDict());
  CHECK(!root["missing"].isArray());
}

TEST("the last of repeated keys counts, in both formats") {
  // plistlib does the same; the members all stay in file order.
  const char *const names[] = {"xml-dict-repeated-key",
                               "bin-dict-last-key-wins"};

  for (const char *name : names) {
    std::string document;
    REQUIRE(ut::readFile(ut::dataDir() + "/plist/cases/" + name + ".plist",
                           document));
    plist::Value root;
    REQUIRE(parses(document, root));
    CHECK_EQ(root.size(), root.keys.size());
    CHECK(root.size() >= 2);
  }

  plist::Value root;
  REQUIRE(parses(xmlDocument("<dict><key>a</key><integer>1</integer>"
                             "<key>a</key><integer>3</integer></dict>"),
                 root));
  CHECK_EQ(root["a"].string, "3");
  CHECK_EQ(root.size(), 2);

  std::string binary;
  REQUIRE(ut::readFile(
      ut::dataDir() + "/plist/cases/bin-dict-last-key-wins.plist", binary));
  REQUIRE(parses(binary, root));
  CHECK_EQ(root["k"].string, "2");
}

TEST("writing a large dictionary does not take quadratic time") {
  // As CodeResources of an app with many files. Comparing every key with
  // every other one takes minutes.
  plist::Value root = plist::makeDict();

  for (int i = 0; i < 200000; ++i) {
    root.keys.push_back("Resources/file" + std::to_string(i));
    root.values.push_back(plist::makeInteger(i));
  }

  root.keys.push_back("Resources/file0");
  root.values.push_back(plist::makeInteger(-1));
  const auto start = std::chrono::steady_clock::now();
  const std::string text = plist::writeXML(root);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(30));
  CHECK_CONTAINS(text, "<key>Resources/file0</key>\n\t<integer>-1</integer>");
  CHECK(text.find("<integer>0</integer>") == std::string::npos);
}

TEST("a failed parse resets the value") {
  plist::Value value;
  REQUIRE(parses(xmlDocument("<dict><key>a</key><true/></dict>"), value));
  REQUIRE(value.isDict());

  CHECK(!parses("<plist><dict>", value));
  CHECK_EQ(value.type, plist::Value::NONE);
  CHECK_EQ(value.size(), 0);
  CHECK(value.keys.empty());
  CHECK(value.string.empty());

  REQUIRE(parses(xmlDocument("<dict><key>a</key><true/></dict>"), value));
  CHECK(!parses("bplist00", value));
  CHECK_EQ(value.type, plist::Value::NONE);
}

TEST("a second parse replaces the value") {
  plist::Value value;
  REQUIRE(parses(xmlDocument("<dict><key>a</key><true/></dict>"), value));
  REQUIRE(parses(xmlDocument("<array><true/></array>"), value));
  CHECK(value.isArray());
  CHECK(value.keys.empty());
  CHECK_EQ(value.size(), 1);
}

// The input text may be the string of the value that receives the result.
TEST("parsing the text that the result will replace") {
  plist::Value value;
  value.type = plist::Value::STRING;
  value.string = xmlDocument("<dict><key>a</key><string>b</string></dict>");
  REQUIRE(parses(value.string, value));
  CHECK_EQ(value["a"].string, "b");

  value = plist::Value();
  value.string = xmlDocument("<dict><key>a</key><string>b</string></dict>");
  CHECK(parses(value.string, value));

  value = plist::Value();
  value.string = "<plist><dict>";
  CHECK(!parses(value.string, value));
  CHECK_EQ(value.type, plist::Value::NONE);
  CHECK(value.string.empty());
}

TEST("the format is found from the first bytes") {
  std::string binary;
  REQUIRE(ut::readFile(
      ut::dataDir() + "/plist/cases/bin-py-dict-simple.plist", binary));
  plist::Value value;
  REQUIRE(parses(binary, value));
  CHECK_EQ(value["a"].string, "1");

  // Anything that starts with "bplist" is binary, and only bplist00 is read.
  CHECK(!parses("bplist00", value));
  CHECK(!parses("bplist", value));
  CHECK(!parses("bplist15" + binary.substr(8), value));
  CHECK(!parses("bplist00<plist><true/></plist>", value));
  // A text that only looks like it is XML.
  CHECK(parses("  <plist><true/></plist>", value));
  CHECK_EQ(value.type, plist::Value::BOOLEAN);
}

TEST("a document of an empty string is not valid") {
  plist::Value value;
  CHECK(!parses("", value));
  CHECK(!parses(" ", value));
  CHECK(!parses(std::string("\0", 1), value));
}

TEST("a changed byte in a valid document never crashes the reader") {
  const char *const names[] = {"xml-py-sdk-like", "bin-py-sdk-like",
                               "bin-py-array-mixed", "xml-py-array-mixed"};

  for (const char *name : names) {
    std::string document;
    REQUIRE(ut::readFile(ut::dataDir() + "/plist/cases/" + name + ".plist",
                           document));

    for (size_t i = 0; i < document.size(); ++i) {
      for (int byte = 0; byte < 256; byte += 17) {
        std::string changed = document;
        changed[i] = static_cast<char>(byte);
        plist::Value value;
        parses(changed, value);
      }
    }
  }
}

TEST("no prefix of a valid document is accepted") {
  const char *const names[] = {"xml-py-sdk-like", "bin-py-sdk-like",
                               "xml-py-dict-nested", "bin-py-dict-nested"};

  for (const char *name : names) {
    std::string document;
    REQUIRE(ut::readFile(ut::dataDir() + "/plist/cases/" + name + ".plist",
                           document));

    for (size_t length = 0; length < document.size(); ++length) {
      plist::Value value;

      // The XML document ends with a newline after </plist>, which is
      // optional.
      if (length >= document.size() - 1 && document.back() == '\n')
        continue;

      if (parses(document.substr(0, length), value))
        ut::fail(__FILE__, __LINE__,
                 std::string(name) + ": accepted the first " +
                     std::to_string(length) + " bytes");
    }
  }
}

//
// Writing XML
//

namespace {

plist::Value sampleValue() {
  plist::Value root = plist::makeDict();
  root.set("zeta", plist::makeString("a & b < c > d \xc3\xa4"));
  root.set("alpha", plist::makeInteger(-42));
  root.set("big", plist::makeInteger(9007199254740993LL));
  root.set("yes", plist::makeBoolean(true));
  root.set("no", plist::makeBoolean(false));

  std::string bytes;

  for (int i = 0; i < 200; ++i)
    bytes += static_cast<char>(i * 13);

  root.set("data", plist::makeData(bytes));
  root.set("short", plist::makeData("\x01\x02\x03"));
  root.set("empty", plist::makeDict());
  root.set("none", plist::makeArray());

  plist::Value list = plist::makeArray();
  list.append(plist::makeString("x"));
  plist::Value inner = plist::makeDict();
  inner.set("k", plist::makeString(""));
  list.append(inner);
  root.set("list", list);
  root.set("alpha", plist::makeInteger(7));
  return root;
}

} // unnamed namespace

TEST("written XML reads back with plistlib") {
  const std::string xml = plist::writeXML(sampleValue());
  REQUIRE(ut::writeFile(ut::tmpDir() + "/out.plist", xml));

  const ut::RunResult result = harness::runPython(
      "import plistlib, sys\n"
      "v = plistlib.load(open(sys.argv[1], 'rb'))\n"
      "expected = {\n"
      "  'zeta': 'a & b < c > d \\u00e4', 'alpha': 7,\n"
      "  'big': 9007199254740993, 'yes': True, 'no': False,\n"
      "  'data': bytes((i * 13) % 256 for i in range(200)),\n"
      "  'short': b'\\x01\\x02\\x03', 'empty': {}, 'none': [],\n"
      "  'list': ['x', {'k': ''}]}\n"
      "assert v == expected, v\n"
      "print(list(v.keys()))\n",
      {ut::tmpDir() + "/out.plist"});
  // plistlib keeps the order of the file.
  CHECK_EQ(result.out, "['alpha', 'big', 'data', 'empty', 'list', 'no', "
                       "'none', 'short', 'yes', 'zeta']\n");
}

TEST("written XML reads back with the reader") {
  const plist::Value value = sampleValue();
  plist::Value read;
  REQUIRE(plist::parse(plist::writeXML(value), read));
  CHECK_EQ(read["zeta"].string, value["zeta"].string);
  CHECK_EQ(read["alpha"].string, "7");
  CHECK_EQ(read["data"].string, value["data"].string);
  CHECK_EQ(read["list"][1]["k"].type, plist::Value::STRING);
  CHECK_EQ(read.size(), 10u);
}

// The layout of CoreFoundation's XML writer, as in the CodeResources files
// of Apple's codesign (taken over with the tests of osxcross-codesign).
// As plutil of macOS 27 writes it, so that the bytes are those of Apple's
// tools, for example in the CodeResources file of a signature.
TEST("written XML has carriage returns as they are") {
  plist::Value value = plist::makeDict();
  value.set("k\rk", plist::makeString("a\r\nb"));
  const std::string xml = plist::writeXML(value);
  CHECK_CONTAINS(xml, "<key>k\rk</key>");
  CHECK_CONTAINS(xml, "<string>a\r\nb</string>");

  plist::Value read;
  REQUIRE(plist::parse(xml, read));
  CHECK_EQ(read["k\rk"].string, "a\r\nb");
}

TEST("the layout of written XML") {
  plist::Value root = plist::makeDict();
  plist::Value files = plist::makeDict();
  files.set("b.txt", plist::makeData(std::string(20, '\xff')));
  files.set("a.txt", plist::makeData(std::string(20, '\0')));
  root.set("files", files);
  root.set("rules", plist::makeDict());
  plist::Value list = plist::makeArray();
  list.append(plist::makeBoolean(true));
  list.append(plist::makeInteger(1));
  root.set("list", list);

  CHECK_EQ(plist::writeXML(root),
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
           "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
           "<plist version=\"1.0\">\n"
           "<dict>\n"
           "\t<key>files</key>\n"
           "\t<dict>\n"
           "\t\t<key>a.txt</key>\n"
           "\t\t<data>\n"
           "\t\tAAAAAAAAAAAAAAAAAAAAAAAAAAA=\n"
           "\t\t</data>\n"
           "\t\t<key>b.txt</key>\n"
           "\t\t<data>\n"
           "\t\t//////////////////////////8=\n"
           "\t\t</data>\n"
           "\t</dict>\n"
           "\t<key>list</key>\n"
           "\t<array>\n"
           "\t\t<true/>\n"
           "\t\t<integer>1</integer>\n"
           "\t</array>\n"
           "\t<key>rules</key>\n"
           "\t<dict/>\n"
           "</dict>\n"
           "</plist>\n");
}

TEST("written data lines shrink with the level") {
  // As plutil of macOS 27 writes them: 76 characters less 8 per level, at
  // most 8 tabs.
  for (int level : {0, 1, 3, 8, 12}) {
    plist::Value value = plist::makeData(std::string(70, '\0'));

    for (int i = 0; i < level; ++i) {
      plist::Value outer = plist::makeArray();
      outer.append(value);
      value = outer;
    }

    const std::string xml = plist::writeXML(value);
    const size_t tabs = level < 8 ? level : 8;
    const std::string first =
        std::string(tabs, '\t') + std::string(76 - 8 * tabs, 'A') + "\n";
    CHECK_CONTAINS(xml, "<data>\n" + first);
  }
}

TEST("written XML has a UID as CoreFoundation writes it") {
  plist::Value value;
  value.type = plist::Value::UID;
  value.string = "7";
  CHECK_CONTAINS(plist::writeXML(value),
                 "<dict>\n\t<key>CF$UID</key>\n\t<integer>7</integer>\n"
                 "</dict>\n");
}

TEST("written XML sorts keys by their UTF-16 code units") {
  plist::Value value = plist::makeDict();
  value.set("\xef\xbc\xa1", plist::makeString("")); // U+FF21
  value.set("\xf0\x9f\x98\x80", plist::makeString("")); // U+1F600
  const std::string xml = plist::writeXML(value);
  CHECK(xml.find("\xf0\x9f\x98\x80") < xml.find("\xef\xbc\xa1"));
}

TEST("check refuses what a property list cannot hold") {
  std::string error;
  CHECK(!plist::check(plist::Value(), plist::XML_FORMAT, error));
  CHECK(!error.empty());
  plist::Value dict = plist::makeDict();
  dict.set("a", plist::makeString(std::string("x\0y", 3)));
  CHECK(!plist::check(dict, plist::XML_FORMAT, error));
  CHECK(plist::check(dict, plist::BINARY_FORMAT, error));
  plist::Value number;
  number.type = plist::Value::REAL;
  number.string = "x";
  CHECK(!plist::check(number, plist::BINARY_FORMAT, error));
  number.type = plist::Value::DATE;
  number.string = "2000-01-01";
  CHECK(!plist::check(number, plist::XML_FORMAT, error));
  CHECK(plist::check(plist::makeInteger(1), plist::XML_FORMAT, error));
}

TEST("NUL bytes after an XML property list") {
  // As in __TEXT,__info_plist of dyld of macOS 26, whose 18 entries
  // Apple's codesign -dv counts.
  plist::Value value;
  CHECK(plist::parse(std::string("<plist version=\"1.0\"><dict><key>a</key>"
                                 "<string>b</string></dict></plist>\n") +
                         std::string(2, '\0'),
                     value));
  CHECK_EQ(value["a"].string, "b");
  CHECK(!plist::parse(std::string("<plist><dict/></plist>\0x", 24), value));
}

TEST("written binary reads back with plistlib") {
  plist::Value value = sampleValue();
  value.set("real", plist::Value());
  value.values.back().type = plist::Value::REAL;
  value.values.back().string = "10.5";
  value.set("date", plist::Value());
  value.values.back().type = plist::Value::DATE;
  value.values.back().string = "2026-11-19T12:00:00Z";
  value.set("negative", plist::makeInteger(-2));
  value.set("many", plist::makeArray());

  for (int i = 0; i < 20; ++i)
    value.values.back().append(plist::makeString("\xf0\x9f\x98\x80"));

  REQUIRE(ut::writeFile(ut::tmpDir() + "/out.plist",
                        plist::writeBinary(value)));
  const ut::RunResult result = harness::runPython(
      "import datetime, plistlib, sys\n"
      "v = plistlib.load(open(sys.argv[1], 'rb'))\n"
      "assert v['zeta'] == 'a & b < c > d \\u00e4', v\n"
      "assert v['big'] == 9007199254740993 and v['negative'] == -2, v\n"
      "assert v['data'] == bytes((i * 13) % 256 for i in range(200))\n"
      "assert v['list'] == ['x', {'k': ''}] and v['empty'] == {}\n"
      "assert v['real'] == 10.5 and v['yes'] is True, v\n"
      "assert v['date'] == datetime.datetime(2026, 11, 19, 12), v['date']\n"
      "assert v['many'] == ['\\U0001f600'] * 20, v['many']\n"
      "print('ok')\n",
      {ut::tmpDir() + "/out.plist"});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out, "ok\n");

  plist::Value read;
  REQUIRE(plist::parse(plist::writeBinary(value), read));
  CHECK_EQ(read["date"].string, "2026-11-19T12:00:00Z");
  CHECK_EQ(read["many"][19].string, "\xf0\x9f\x98\x80");
}

TEST("a binary date keeps its fraction of a second") {
  // An array of the dates 0.75, -0.25 and 1.5 seconds after 2001.
  const std::string binary("bplist00"
                           "\xa3\x01\x02\x03"
                           "\x33\x3f\xe8\0\0\0\0\0\0"
                           "\x33\xbf\xd0\0\0\0\0\0\0"
                           "\x33\x3f\xf8\0\0\0\0\0\0"
                           "\x08\x0c\x15\x1e"
                           "\0\0\0\0\0\0\x01\x01"
                           "\0\0\0\0\0\0\0\x04"
                           "\0\0\0\0\0\0\0\0"
                           "\0\0\0\0\0\0\0\x27",
                           8 + 4 + 27 + 4 + 32);
  plist::Value value;
  REQUIRE(plist::parse(binary, value));
  CHECK_EQ(value[0].string, "2001-01-01T00:00:00Z");
  CHECK_EQ(value[1].string, "2000-12-31T23:59:59Z");
  CHECK_EQ(plist::writeBinary(value), binary);

  // A new text counts, not the number that the date had.
  value.values[0].string = "2026-11-19T12:00:00Z";
  plist::Value read;
  REQUIRE(plist::parse(plist::writeBinary(value), read));
  CHECK_EQ(read[0].string, "2026-11-19T12:00:00Z");
  CHECK_EQ(read[0].seconds, 816782400.0);
}

TEST("a null of a binary property list is written back as null") {
  plist::Value array = plist::makeArray();
  array.append(plist::Value());
  array.append(plist::makeString(""));
  plist::Value value = plist::makeDict();
  value.set("list", array);
  value.set("none", plist::Value());

  plist::Value read;
  REQUIRE(plist::parse(plist::writeBinary(value), read));
  CHECK_EQ(read["list"][0].type, plist::Value::NONE);
  CHECK_EQ(read["list"][1].type, plist::Value::STRING);
  REQUIRE(read.size() == 2u);
  CHECK_EQ(read.values[1].type, plist::Value::NONE);

  // A null as the whole document.
  const std::string root = plist::writeBinary(plist::Value());
  CHECK_EQ(root.substr(0, 9), std::string("bplist00\0", 9));
  REQUIRE(plist::parse(root, read));
  CHECK_EQ(read.type, plist::Value::NONE);
}

// plutil of macOS 27 reads a leading zero as decimal.
TEST("written binary integers are decimal unless they start with 0x") {
  plist::Value xml;
  REQUIRE(plist::parse("<plist><array><integer>010</integer>"
                       "<integer>019</integer><integer>08</integer>"
                       "<integer>-010</integer><integer>+010</integer>"
                       "<integer>0x10</integer><integer>-0X10</integer>"
                       "<integer>018446744073709551615</integer>"
                       "</array></plist>",
                       xml));

  // Set by a caller, not by parse().
  plist::Value other = plist::makeInteger(1);
  other.string = "1x";
  xml.append(other);

  REQUIRE(ut::writeFile(ut::tmpDir() + "/out.plist", plist::writeBinary(xml)));
  const ut::RunResult result = harness::runPython(
      "import plistlib, sys\n"
      "print(plistlib.load(open(sys.argv[1], 'rb')))\n",
      {ut::tmpDir() + "/out.plist"});
  CHECK_EQ(result.out,
           "[10, 19, 8, -10, 10, 16, -16, 18446744073709551615, 0]\n");
}

// The seconds that plutil -convert binary1 of macOS 26 wrote for each
// <date>, so that the fields out of range and the years that wrap to 32
// bits are read as CoreFoundation reads them.
TEST("written binary dates have the seconds of CoreFoundation") {
  const struct {
    const char *text;
    double seconds;
  } cases[] = {
      {"2026-11-19T12:00:00Z", 816782400.0},
      {"2026-00-00T00:00:00Z", 788832000.0},
      {"2026-13-01T00:00:00Z", 820454400.0},
      {"2026-99-99T00:00:00Z", 797385600.0},
      {"2026-02-30T00:00:00Z", 794102400.0},
      {"2026-01-01T99:99:99Z", 789280839.0},
      {"0000000002026-01-01T00:00:00Z", 788918400.0},
      {"-0-01-01T00:00:00Z", -63145526400.0},
      {"-1-02-29T00:00:00Z", -63171964800.0},
      {"-401-13-01T00:00:00Z", -75768307200.0},
      {"99999-01-01T00:00:00Z", 3092518137600.0},
      // The date of the fuzz finding, with two digits in each field.
      {"777777777776-02-01T02:00:00Z", 1.22660357400936e16},
      // A second fuzz finding (days * 86400 overflowed).
      {"3333333333333-01-01T00:00:00Z", 1.38443389252128e16},
      {"2147483648-01-01T00:00:00Z", 6.77679752552256e16},
      {"-2147483648-01-01T00:00:00Z", 6.77679752552256e16},
      {"-2147481647-01-01T00:00:00Z", -6.7768038400752e16},
      {"4294967296-01-01T00:00:00Z", -63145526400.0},
      {"12345678901234567890-01-01T00:00:00Z", -1.10540579242176e16},
      // Not a date; parse() rejects it.
      {"777777777776-2-1T2:0:00", 0.0}};

  for (const auto &entry : cases) {
    plist::Value value;
    value.type = plist::Value::DATE;
    value.string = entry.text;
    const std::string binary = plist::writeBinary(value);
    REQUIRE(binary.size() > 17);
    CHECK_EQ(static_cast<unsigned char>(binary[8]), 0x33u);
    uint64_t bits = 0;

    for (size_t i = 9; i < 17; ++i)
      bits = bits << 8 | static_cast<unsigned char>(binary[i]);

    double seconds;
    memcpy(&seconds, &bits, sizeof(seconds));
    CHECK_EQ(seconds, entry.seconds);
  }
}

// The format of Apple's binary property lists (CFBinaryPList.c of
// CoreFoundation): objects, the table of their offsets and a trailer.
TEST("the bytes of a written binary property list") {
  plist::Value value = plist::makeDict();
  value.set("a", plist::makeString("b"));
  const std::string expected("bplist00"
                             "\xd1\x01\x02"
                             "\x51\x61"
                             "\x51\x62"
                             "\x08\x0b\x0d"
                             "\0\0\0\0\0\0\x01\x01"
                             "\0\0\0\0\0\0\0\x03"
                             "\0\0\0\0\0\0\0\0"
                             "\0\0\0\0\0\0\0\x0f",
                             8 + 3 + 2 + 2 + 3 + 32);
  CHECK_EQ(plist::writeBinary(value), expected);
}

TEST("equal values of a binary property list are written once") {
  // As plutil of macOS 27 writes it: data objects are not shared.
  plist::Value value = plist::makeArray();

  for (int i = 0; i < 2; ++i)
    value.append(plist::makeString("a"));

  for (int i = 0; i < 2; ++i)
    value.append(plist::makeInteger(5));

  for (int i = 0; i < 2; ++i)
    value.append(plist::makeData("abc"));

  const std::string expected("bplist00"
                             "\xa6\x01\x01\x02\x02\x03\x04"
                             "\x51\x61"
                             "\x10\x05"
                             "\x43\x61\x62\x63"
                             "\x43\x61\x62\x63"
                             "\x08\x0f\x11\x13\x17"
                             "\0\0\0\0\0\0\x01\x01"
                             "\0\0\0\0\0\0\0\x05"
                             "\0\0\0\0\0\0\0\0"
                             "\0\0\0\0\0\0\0\x1b",
                             8 + 7 + 2 + 2 + 4 + 4 + 5 + 32);
  CHECK_EQ(plist::writeBinary(value), expected);
}

TEST("removing a key removes all members with it") {
  plist::Value dict = plist::makeDict();
  dict.set("a", plist::makeString("1"));
  dict.set("b", plist::makeString("2"));
  dict.keys.push_back("a");
  dict.values.push_back(plist::makeString("3"));
  dict.remove("a");
  REQUIRE(dict.size() == 1u);
  CHECK_EQ(dict.keys[0], "b");
  CHECK_EQ(dict["b"].string, "2");
  dict.remove("missing");
  CHECK_EQ(dict.size(), 1u);
}

TEST("plist: the seconds of a date") {
  plist::Value date;
  date.type = plist::Value::DATE;
  date.string = "2001-01-02T00:00:00Z";
  CHECK_EQ(plist::getDateSeconds(date), 86400.0);
  date.seconds = 86400.5;
  CHECK_EQ(plist::getDateSeconds(date), 86400.5);
  date.string = "x";
  CHECK_EQ(plist::getDateSeconds(date), 0.0);
}
