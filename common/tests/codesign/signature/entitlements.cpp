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

#include "common/codesign/signature/entitlements.h"

#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string plistText(const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<plist version=\"1.0\">\n" +
         body + "</plist>\n";
}

} // unnamed namespace

TEST("DER entitlements of a small dictionary") {
  util::Bytes der;
  std::string error;
  REQUIRE(signature::encodeEntitlements(
      plistText("<dict><key>b</key><true/><key>a</key>"
                "<array><string>x</string><integer>5</integer></array>"
                "</dict>"),
      der, error));

  // [APPLICATION 16] { INTEGER 1, [CONTEXT 16] { SEQUENCE { "a", [x, 5] },
  // SEQUENCE { "b", TRUE } } }, the keys sorted.
  CHECK_EQ(util::toHex(der), "701a" "020101" "b015"
                             "300b" "0c0161" "3006" "0c0178" "020105"
                             "3006" "0c0162" "0101ff");

  plist::Value value;
  REQUIRE(signature::decodeEntitlements(der, value, error));
  REQUIRE(value.isDict());
  CHECK_EQ(value.keys, std::vector<std::string>({"a", "b"}));
  CHECK_EQ(value["a"][0].string, "x");
  CHECK_EQ(value["a"][1].string, "5");
  CHECK(value["b"].boolean);
}

TEST("DER entitlements as openssl asn1parse reads them") {
  util::Bytes der;
  std::string error;
  REQUIRE(signature::encodeEntitlements(
      plistText("<dict>"
                "<key>com.apple.security.get-task-allow</key><true/>"
                "<key>com.apple.application-identifier</key>"
                "<string>TEAM.com.example</string>"
                "<key>neg</key><integer>-300</integer>"
                "<key>nested</key><dict><key>z</key><false/></dict>"
                "</dict>"),
      der, error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.der", util::toString(der)));
  const std::string out =
      harness::runOpenSSL({"asn1parse", "-inform", "DER", "-in", "e.der"})
          .out;
  CHECK_CONTAINS(out, "appl [ 16 ]");
  CHECK_CONTAINS(out, ":com.apple.application-identifier");
  CHECK_CONTAINS(out, ":TEAM.com.example");
  CHECK_CONTAINS(out, "INTEGER           :-012C");
  CHECK_CONTAINS(out, "cont [ 16 ]");
  CHECK_EQ(out.find(":com.apple.application-identifier") <
               out.find(":com.apple.security.get-task-allow"),
           true);
}

TEST("entitlements that cannot be encoded") {
  struct Case {
    const char *name;
    std::string plist;
    const char *error;
  };

  const Case cases[] = {
      {"not a plist", "nonsense",
       "the entitlements are not a valid property list"},
      {"array", plistText("<array/>"), "the entitlements are not a dictionary"},
      {"real", plistText("<dict><key>a</key><real>1.5</real></dict>"),
       "the entitlements may only have booleans, integers, strings, arrays "
       "and dictionaries"},
      {"data", plistText("<dict><key>a</key><data>AA==</data></dict>"),
       "the entitlements may only have booleans, integers, strings, arrays "
       "and dictionaries"},
      {"large integer",
       plistText("<dict><key>a</key><integer>18446744073709551615</integer>"
                 "</dict>"),
       "the integer 18446744073709551615 is too large for the entitlements"},
      {"binary", "bplist00", "the entitlements are a binary property list, not "
                             "XML"},
      {"repeated key",
       plistText("<dict><key>a</key><true/><key>a</key><false/></dict>"),
       "the entitlements have the key \"a\" twice"},
      {"repeated key inside",
       plistText("<dict><key>a</key><array><dict><key>b</key><true/>"
                 "<key>b</key><true/></dict></array></dict>"),
       "the entitlements have the key \"b\" twice"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    util::Bytes der;
    std::string error;
    CHECK(!signature::encodeEntitlements(c.plist, der, error));
    CHECK_EQ(error, c.error);
  }
}

// What Apple's codesign on macOS 26 refused and accepted.
TEST("XML that Apple's codesign does not read in entitlements") {
  const auto encode = [](const std::string &xml) {
    util::Bytes der;
    std::string error;
    return signature::encodeEntitlements(xml, der, error);
  };
  const auto dict = [](const std::string &members) {
    return plistText("<dict>" + members + "</dict>");
  };
  const std::string key = "<key>a</key>";

  for (const char *value :
       {"<string><![CDATA[x]]></string>", "<string>&#65;</string>",
        "<string>&#x41;</string>", "<string>a<!-- c -->b</string>",
        "<true></true>", "<true> </true>", "<false />", "<array ></array>",
        "<array\t></array>", "<array></array >", "<dict />", "<string />",
        "<integer>+5</integer>", "<integer> 5</integer>",
        "<integer>-0x10</integer>", "<integer>0xFF</integer>",
        "<integer>&#53;</integer>", "\r<true/>", "\f<true/>",
        "<!-- a -- b --><true/>", "<!-- a ---><true/>",
        "<![CDATA[x]]><true/>"}) {
    ut::Context context(value);
    CHECK(!encode(dict(key + value)));
  }

  CHECK(!encode(dict("<key><![CDATA[a]]></key><true/>")));
  CHECK(!encode(dict("<key>&#65;</key><true/>")));
  CHECK(!encode(dict("<key></key><true/>")));
  CHECK(!encode(dict("<key/><true/>")));
  CHECK(!encode(dict(key + "<array><dict><key></key><true/></dict></array>")));
  CHECK(!encode("<?xml version=\"1.0\"?>\r\n" + dict(key + "<true/>")));
  CHECK(!encode("<plist version='1.0'><dict/></plist>"));
  CHECK(!encode("<!DOCTYPE plist []><plist><dict/></plist>"));

  for (const char *value :
       {"<string>&amp;&lt;&gt;&quot;&apos;</string>", "<string>a\r\nb</string>",
        "<string/>", "<string></string>", "<array/>", "<dict/>", "<true/>",
        "<integer>-010</integer>", "<integer>0x7fff</integer>",
        "\t\n<true/>", "<!-- a - b --><true/>", "<!----><true/>",
        "<?x a>b ?><true/>"}) {
    ut::Context context(value);
    CHECK(encode(dict(key + value)));
  }

  CHECK(encode("\xef\xbb\xbf" + dict(key + "<true/>")));
  CHECK(encode(dict(key + "<true/>") + "\r\n"));
  CHECK(encode("<dict/>"));

  util::Bytes der;
  std::string error;
  CHECK(!signature::encodeEntitlements(
      "<dict>\n<key>a</key>\n<string><![CDATA[x]]></string>\n</dict>\n", der,
      error));
  CHECK_EQ(error, "syntax error near line 3");
}

TEST("entitlements nested as deeply as Apple's codesign takes them") {
  const auto encode = [](int arrays, const std::string &leaf) {
    std::string open, close;

    for (int i = 0; i < arrays; ++i) {
      open += "<array>";
      close += "</array>";
    }

    util::Bytes der;
    std::string error;
    return signature::encodeEntitlements(
        plistText("<dict><key>a</key>" + open + leaf + close + "</dict>"), der,
        error);
  };

  CHECK(encode(12, ""));
  CHECK(!encode(13, ""));
  CHECK(encode(11, "<true/>"));
  CHECK(!encode(12, "<true/>"));
}

TEST("entitlement integers with a leading zero are decimal") {
  const auto encode = [](const std::string &number) {
    util::Bytes der;
    std::string error;
    REQUIRE(signature::encodeEntitlements(
        plistText("<dict><key>a</key><integer>" + number + "</integer></dict>"),
        der, error));
    return der;
  };

  CHECK(encode("010") == encode("10"));
  CHECK(encode("-010") == encode("-10"));
  CHECK(encode("0x10") == encode("16"));
}

TEST("damaged DER entitlements") {
  const char *cases[] = {"", "7003020102", "7005020101b000ff",
                         "7007020101b0023000"};

  for (const char *text : cases) {
    ut::Context context(text);
    util::Bytes der;
    REQUIRE(util::fromHex(text, der));
    plist::Value value;
    std::string error;
    CHECK(!signature::decodeEntitlements(der, value, error));
    CHECK(!error.empty());
  }
}
