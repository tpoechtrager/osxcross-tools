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

// plist::load() (base/plist/load.h). The expected values are what plutil of
// macOS 27.3 reads and refuses (-lint, -p and -convert xml1).

#include <string>
#include <vector>

#include <stdint.h>

#include "common/base/plist/load.h"
#include "test-framework/test.h"

namespace {

std::string wrap(const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<plist version=\"1.0\">\n" +
         body + "\n</plist>\n";
}

// A binary list of the given objects, with one byte offsets and references.
std::string binary(const std::vector<std::string> &objects) {
  std::string out = "bplist00", table;

  for (const std::string &object : objects) {
    table += static_cast<char>(out.size());
    out += object;
  }

  const size_t start = out.size();
  out += table;
  out += std::string(5, '\0') + '\0';
  out += '\x01';
  out += '\x01';

  auto number = [&](uint64_t value) {
    for (int i = 7; i >= 0; --i)
      out += static_cast<char>(value >> (8 * i) & 0xff);
  };

  number(objects.size());
  number(0);
  number(start);
  return out;
}

bool loads(const std::string &data, plist::Format format) {
  plist::Loaded loaded;
  const bool ok = plist::load(data, false, loaded);
  CHECK(ok);
  CHECK_EQ(static_cast<int>(loaded.format), static_cast<int>(format));
  return ok;
}

std::string errorOf(const std::string &data) {
  plist::Loaded loaded;
  CHECK(!plist::load(data, false, loaded));
  CHECK_EQ(loaded.value.type, plist::Value::NONE);
  return loaded.error;
}

} // unnamed namespace

TEST("load: the layouts of XML that CoreFoundation reads") {
  plist::Loaded loaded;
  REQUIRE(plist::load("<plist><dict/></plist>", false, loaded));
  CHECK_EQ(loaded.value.type, plist::Value::DICT);
  REQUIRE(plist::load("<dict><key>a</key><true/></dict>", false, loaded));
  CHECK_EQ(loaded.value["a"].type, plist::Value::BOOLEAN);
  REQUIRE(plist::load(wrap("<dict/>") + "junk\n", false, loaded));
  REQUIRE(plist::load(wrap("<dict a=\"1\"/>"), false, loaded));
  REQUIRE(plist::load(wrap("<array><key>a</key></array>"), false, loaded));
  CHECK_EQ(loaded.value[0].string, "a");
  CHECK(loads(wrap("<dict/>"), plist::XML_FORMAT));
}

TEST("load: XML errors") {
  CHECK_CONTAINS(errorOf(wrap("<dict/><dict/>")), "one object");
  CHECK_CONTAINS(errorOf(wrap("")), "empty plist tag");
  CHECK_CONTAINS(errorOf(wrap("<dict><kee>a</kee></dict>")), "at line 3");
  CHECK_CONTAINS(errorOf(wrap("<dict><string>a</string></dict>")),
                 "non-key");
  CHECK_CONTAINS(errorOf(wrap("<dict><key>a</key></dict>")),
                 "Value missing");
  CHECK_CONTAINS(errorOf(wrap("<string>&nbsp;</string>")), "escape");
  CHECK_CONTAINS(errorOf(wrap("<dict><key>a</key><string>b</integer></dict>")),
                 "Close tag");
  CHECK(!errorOf(wrap("<dict/>").substr(0, 50)).empty());
}

TEST("load: numbers and dates of XML") {
  for (const char *text : {" 5 ", "", "5a", "18446744073709551616",
                           "-9223372036854775809"})
    errorOf(wrap(std::string("<integer>") + text + "</integer>"));

  for (const char *text : {"x", "", "1.5 ", "e5"})
    errorOf(wrap(std::string("<real>") + text + "</real>"));

  for (const char *text : {"inf", "+infinity", "-infinity", "nan", "3",
                           "1e100", "-2.5e-7"}) {
    plist::Loaded loaded;
    CHECK(plist::load(wrap(std::string("<real>") + text + "</real>"),
                      false, loaded));
  }

  for (const char *text :
       {"2000-01-01T00:00:00", "2000-01-01T00:00:00+01:00", "2000-01-01",
        " 2000-01-01T00:00:00Z"})
    errorOf(wrap(std::string("<date>") + text + "</date>"));
}

TEST("load: data of XML decodes like CoreFoundation") {
  const struct {
    const char *text, *bytes;
    size_t size;
  } cases[] = {{"AAECAwQF", "\0\1\2\3\4\5", 6},
               {"AAE", "", 0},
               {"A!A=E", "\0\0\4", 3},
               {"", "", 0}};

  for (const auto &item : cases) {
    plist::Loaded loaded;
    REQUIRE(plist::load(wrap(std::string("<data>") + item.text + "</data>"),
                        false, loaded));
    CHECK_EQ(loaded.value.string, std::string(item.bytes, item.size));
  }
}

TEST("load: encodings") {
  plist::Loaded loaded;
  const std::string xml = wrap("<string>\xc3\xa9</string>");
  std::string utf16 = "\xff\xfe";

  // The text has no characters above U+00FF.
  for (size_t i = 0; i < xml.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(xml[i]);

    if (c == 0xc3)
      c = static_cast<unsigned char>(0xc0 |
                                     (static_cast<unsigned char>(xml[++i]) &
                                      0x3f));

    utf16 += static_cast<char>(c);
    utf16 += '\0';
  }

  REQUIRE(plist::load(utf16, false, loaded));
  CHECK_EQ(loaded.value.string, "\xc3\xa9");
  REQUIRE(plist::load("<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>"
                      "<plist><string>\xe9</string></plist>", false, loaded));
  CHECK_EQ(loaded.value.string, "\xc3\xa9");
  REQUIRE(plist::load("\xef\xbb\xbf" + wrap("<dict/>"), false, loaded));
  CHECK_CONTAINS(errorOf(wrap("<string>\xff\xfe</string>")), "encoding");
  CHECK_CONTAINS(errorOf(std::string("\xff\xfe\x00\xd8", 4)),
                 "encoding");
}

TEST("load: OpenStep and strings") {
  plist::Loaded loaded;
  REQUIRE(plist::load("hello\n", false, loaded));
  CHECK_EQ(loaded.value.string, "hello");
  CHECK(loads("{ a = 1; }", plist::OPENSTEP_FORMAT));
  REQUIRE(plist::load("\"a\" = \"1\";\n/* c */\n\"b\" = \"two\";\nc;\n",
                      false, loaded));
  CHECK_EQ(loaded.value["c"].string, "c");
  REQUIRE(plist::load("  \n\n", false, loaded));
  CHECK_EQ(loaded.value.type, plist::Value::DICT);
  CHECK_EQ(loaded.value.size(), 0u);
  REQUIRE(plist::load("<0001 02>", false, loaded));
  CHECK_EQ(loaded.value.string, std::string("\0\1\2", 3));
  errorOf("");
  errorOf("hello world\n");
  errorOf("{ a = 1 }");
  errorOf("{\"a\":1}");
}

TEST("load: repeated keys") {
  plist::Loaded loaded;
  // The text formats keep the last value, the binary format the first.
  REQUIRE(plist::load(wrap("<dict><key>k</key><string>a</string>"
                           "<key>k</key><string>b</string></dict>"),
                               false, loaded));
  CHECK_EQ(loaded.value.size(), 1u);
  CHECK_EQ(loaded.value["k"].string, "b");
  REQUIRE(plist::load(binary({std::string("\xd2\x01\x01\x02\x03", 5),
                              "\x51k", "\x51" "a", "\x51" "b"}),
                                  false, loaded));
  CHECK_EQ(loaded.value.size(), 1u);
  CHECK_EQ(loaded.value["k"].string, "a");
}

TEST("load: binary lists") {
  plist::Loaded loaded;
  REQUIRE(plist::load(binary({std::string("\xc1\x01", 2), "\x51" "a"}),
                      false, loaded));
  CHECK(loaded.hasSet);
  CHECK_EQ(loaded.format, plist::BINARY_FORMAT);
  REQUIRE(plist::load(binary({std::string("\xa1\x01", 2), "\x09"}),
                      false, loaded));
  CHECK(!loaded.hasSet);
  errorOf("bplist00");
  errorOf(plist::writeBinary(plist::makeString("x")).substr(0, 9));
  // A word that is shorter than the magic.
  CHECK(loads("bplis", plist::OPENSTEP_FORMAT));
}

TEST("load: JSON only where it is asked for") {
  plist::Loaded loaded;
  REQUIRE(plist::load("{\"a\":[1,2.50,true,null,\"s\",],/* c */}", true,
                      loaded));
  CHECK_EQ(loaded.format, plist::JSON_FORMAT);
  CHECK_EQ(loaded.value["a"][0].string, "1");
  CHECK_EQ(loaded.value["a"][1].type, plist::Value::REAL);
  CHECK_EQ(loaded.value["a"][1].string, "2.5");
  CHECK_EQ(loaded.value["a"][3].type, plist::Value::NONE);
  CHECK(!plist::load("{\"a\":1} x", true, loaded));
  CHECK(!loaded.jsonError.empty());
  CHECK(!plist::load("{\"a\":1}", false, loaded));
  REQUIRE(plist::load("42", true, loaded));
  CHECK_EQ(loaded.value.type, plist::Value::STRING);
  REQUIRE(plist::load("[18446744073709551615, 18446744073709551616, -0.0]",
                      true, loaded));
  CHECK_EQ(loaded.value[0].type, plist::Value::INTEGER);
  CHECK_EQ(loaded.value[1].type, plist::Value::REAL);
  CHECK_EQ(loaded.value[2].string, "-0.0");
}

TEST("load: numbers have the text that CoreFoundation writes") {
  plist::Loaded loaded;
  REQUIRE(plist::load(wrap("<array><integer>0x1F</integer><integer>-0x10"
                           "</integer><integer>+5</integer><integer>007"
                           "</integer><real>0.1</real><real>-0.0</real>"
                           "<real>inf</real><real>1e15</real></array>"),
                      false, loaded));
  const char *const texts[] = {"31",  "-16", "5",
                               "7",   "0.10000000000000001",
                               "-0.0", "+infinity", "1000000000000000"};

  for (size_t i = 0; i < 8; ++i)
    CHECK_EQ(loaded.value[static_cast<int>(i)].string, texts[i]);
}

TEST("load: a NUL reference and dates that carry over") {
  plist::Loaded loaded;
  REQUIRE(plist::load(wrap("<string>a&#0;b</string>"), false, loaded));
  CHECK_EQ(loaded.value.string, std::string("a\0b", 3));
  REQUIRE(plist::load(wrap("<date>2023-02-30T00:00:00Z</date>"), false,
                      loaded));
  CHECK_EQ(loaded.value.string, "2023-03-02T00:00:00Z");
  plist::Value value;
  CHECK(!plist::parse(wrap("<string>a&#0;b</string>"), value));
  CHECK_CONTAINS(errorOf("<plist><dict/>\n"), "unexpected EOF");
  CHECK_CONTAINS(errorOf(wrap("<dict><kee>a</kee></dict>")),
                 "unknown tag kee");
}
