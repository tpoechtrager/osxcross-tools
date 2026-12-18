/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "signature/entitlements.h"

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
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    util::Bytes der;
    std::string error;
    CHECK(!signature::encodeEntitlements(c.plist, der, error));
    CHECK_EQ(error, c.error);
  }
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

TEST("the flags of the executable segment that entitlements ask for") {
  // Apple's codesign on macOS 26 wrote 0xd1 for this property list into
  // an executable: 0x1 for the executable, 0x10 for get-task-allow, 0x40
  // for dynamic-codesigning and 0x80 for skipping library validation. The
  // debugger entitlement is a string and run-unsigned-code is false.
  const std::string plist =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>get-task-allow</key><true/>"
      "<key>dynamic-codesigning</key><true/>"
      "<key>com.apple.private.skip-library-validation</key><true/>"
      "<key>run-unsigned-code</key><false/>"
      "<key>com.apple.private.cs.debugger</key><string>yes</string>"
      "</dict></plist>\n";
  CHECK_EQ(signature::getExecSegFlags(plist), 0xd0u);

  CHECK_EQ(signature::getExecSegFlags(
               "<plist><dict><key>run-unsigned-code</key><true/>"
               "<key>com.apple.private.cs.debugger</key><true/>"
               "<key>com.apple.private.amfi.can-load-cdhash</key><true/>"
               "<key>com.apple.private.amfi.can-execute-cdhash</key><true/>"
               "</dict></plist>"),
           0x330u);
  CHECK_EQ(signature::getExecSegFlags("<plist><dict/></plist>"), 0u);
  CHECK_EQ(signature::getExecSegFlags("not a plist"), 0u);
}
