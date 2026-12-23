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

#include "common/codesign/requirements/requirements.h"

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes compileOrFail(const std::string &text) {
  util::Bytes blob;
  std::string error;

  if (!requirements::compile(text, blob, error))
    FAIL("cannot compile '" + text + "': " + error);

  return blob;
}

std::string roundTrip(const std::string &text) {
  std::string out, error;
  REQUIRE(requirements::decompile(compileOrFail(text), out, error));
  return out;
}

// Apple Root CA, from https://www.apple.com/certificateauthority/.
const char *const AppleRootCA =
    "MIIEuzCCA6OgAwIBAgIBAjANBgkqhkiG9w0BAQUFADBiMQswCQYDVQQGEwJVUzETMBEG"
    "A1UEChMKQXBwbGUgSW5jLjEmMCQGA1UECxMdQXBwbGUgQ2VydGlmaWNhdGlvbiBBdXRo"
    "b3JpdHkxFjAUBgNVBAMTDUFwcGxlIFJvb3QgQ0EwHhcNMDYwNDI1MjE0MDM2WhcNMzUw"
    "MjA5MjE0MDM2WjBiMQswCQYDVQQGEwJVUzETMBEGA1UEChMKQXBwbGUgSW5jLjEmMCQG"
    "A1UECxMdQXBwbGUgQ2VydGlmaWNhdGlvbiBBdXRob3JpdHkxFjAUBgNVBAMTDUFwcGxl"
    "IFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDkkakJH5HbHkdQ"
    "6wXtXnmELes2oldMVeyLGYne+Uts9QerIjAC6Bg++FAJ039BqJj50cpmnCRrEdCju+Qb"
    "KsMflZ56DKRHi1vUFjczy8QPTc4UadHJGXL1XQ7Vf1+b8iUDulWPTV0N8WQ1IxVLFVkd"
    "s5T39pyez1C6wVhQZ48ItCD3y6wsIG9wtj8BMIy3Q88PnT3zK0koGsj+zrW5DtleHNbL"
    "PbU6rfQPDgCSC7EhFi501TwN22IWq6NxkkdTVcGvL0Gz+PvjcM3mo0xFfh9Ma1CWQYnE"
    "dGILEINBhzOKgbEwWOxaBDKMaLOPHd5lc/9nXmW8Sdh2nzMUZaF3lMktAgMBAAGjggF6"
    "MIIBdjAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4EFgQUK9Bp"
    "R5R2Cf70a40uQKb3R01/CF4wHwYDVR0jBBgwFoAUK9BpR5R2Cf70a40uQKb3R01/CF4w"
    "ggERBgNVHSAEggEIMIIBBDCCAQAGCSqGSIb3Y2QFATCB8jAqBggrBgEFBQcCARYeaHR0"
    "cHM6Ly93d3cuYXBwbGUuY29tL2FwcGxlY2EvMIHDBggrBgEFBQcCAjCBthqBs1JlbGlh"
    "bmNlIG9uIHRoaXMgY2VydGlmaWNhdGUgYnkgYW55IHBhcnR5IGFzc3VtZXMgYWNjZXB0"
    "YW5jZSBvZiB0aGUgdGhlbiBhcHBsaWNhYmxlIHN0YW5kYXJkIHRlcm1zIGFuZCBjb25k"
    "aXRpb25zIG9mIHVzZSwgY2VydGlmaWNhdGUgcG9saWN5IGFuZCBjZXJ0aWZpY2F0aW9u"
    "IHByYWN0aWNlIHN0YXRlbWVudHMuMA0GCSqGSIb3DQEBBQUAA4IBAQBcNplMLXi37Yyb"
    "3PN3m/J20ncwT8EfhYOFG5k9RzfyqZtAjizUsZAS2L70c5vu0mQPy3lPNNiiPvl4/2vI"
    "B+x9OYOLUyDTOMSxv5pPCmv/K/xZpwUJfBdAVhEedNO3iyM7R6PVbyTi69G3cN8PReEn"
    "yvFteO3ntRcXqNx+IjXKJdXZD9Zr1KIkIxH3oayPc4FgxhtbCS+SsvhESPBgOJ4V9T0m"
    "ZyCKM2r3DYLP3uujL/lTaltkwGMzd/c6ByxW69oPIQ7aunMZT7XZNn/Bh1XZp5m5MkL7"
    "2NVxnn6hUrcbvZNCJBIqxw8dtk2cXmPIS4AXUKqK1drk/NAJBzewdXUh";

bool satisfies(const std::string &text,
               const requirements::Context &context) {
  bool satisfied = false;
  std::string error;
  REQUIRE(requirements::evaluate(compileOrFail(text), context, satisfied,
                                 error));
  return satisfied;
}

} // unnamed namespace

// The layout of requirement.h: magic, length, kind 1, then the operations
// as big-endian words; strings with their length, padded to 4 bytes.
TEST("the compiled form") {
  CHECK_EQ(util::toHex(compileOrFail("identifier \"a\" and anchor apple")),
           "fade0c00" "00000020" "00000001"
           "00000006"                         // and
           "00000002" "00000001" "61000000"   // identifier "a"
           "00000003");                       // anchor apple

  CHECK_EQ(util::toHex(compileOrFail(
               "certificate leaf[subject.OU] = ABC or "
               "certificate 1[field.1.2.840.113635.100.6.2.6]")),
           "fade0c00" "00000050" "00000001"
           "00000007"                         // or
           "0000000b" "00000000"              // cert field, leaf
           "0000000a" "7375626a6563742e4f550000" // "subject.OU"
           "00000001" "00000003" "41424300"   // = "ABC"
           "0000000e" "00000001"              // cert generic, slot 1
           "0000000a" "2a864886f763640602060000" // the OID without tag
           "00000000");                       // exists

  const util::Bytes set = compileOrFail("designated => always");
  CHECK_EQ(util::toHex(set), "fade0c01" "00000024" "00000001"
                             "00000003" "00000014"
                             "fade0c00" "00000010" "00000001"
                             "00000001");
}

TEST("decompiled text reads back the same") {
  const char *texts[] = {
      "identifier \"com.example.app\" and anchor apple generic and "
      "certificate leaf[subject.CN] = \"Apple Development: A B (XYZ)\" and "
      "certificate 1[field.1.2.840.113635.100.6.2.1] /* exists */",
      "anchor apple generic and identifier \"com.google.Chrome\" and "
      "(certificate leaf[field.1.2.840.113635.100.6.1.9] /* exists */ or "
      "certificate 1[field.1.2.840.113635.100.6.2.6] /* exists */ and "
      "certificate leaf[field.1.2.840.113635.100.6.1.13] /* exists */ and "
      "certificate leaf[subject.OU] = EQHXZ8M8AV)",
      "cdhash H\"0123456789abcdef0123456789abcdef01234567\"",
      "identifier x and certificate root = "
      "H\"611e5b662c593a08ff58d14ae22452d198df6c60\"",
      "! (always or never)",
      "info[CFBundleVersion] >= \"10\" and entitlement[com.apple.x] /* "
      "exists */",
      "info[A] = b* and info[B] = *c and info[C] ~ d",
      "info[\"a-b\"] = \"x.y\"* and identifier \"true\" and identifier "
      "\"1a\" and identifier \"\"",
      "certificate leaf trusted and anchor trusted and platform = 1 and "
      "notarized and legacy",
      "certificate 2[policy.1.2.3] absent ",
  };

  // The quotes are those of Apple's codesign on macOS 26 (identifier
  // helper, identifier "rsa-macos11", identifier "com.example.app") and of
  // its rules in Security-61901.120.67: none for letters and digits (and
  // dots in keys) unless the text starts with a digit or is a word of the
  // language.
  for (const char *text : texts) {
    ut::Context context(text);
    CHECK_EQ(roundTrip(text), text);
  }

  CHECK_EQ(roundTrip("host => anchor apple designated => identifier a"),
           "host => anchor apple\ndesignated => identifier a\n");
  // Equivalent spellings.
  CHECK_EQ(roundTrip("identifier = a and anchor = H\"" + std::string(40, '0') +
                     "\" and cert leaf [subject.CN] exists"),
           "identifier a and certificate root = H\"" + std::string(40, '0') +
               "\" and certificate leaf[subject.CN] /* exists */");
}

// The tokens of Apple's lexer (requirements.grammar in
// libsecurity_codesigning). The texts are those of csreq -t on macOS 26
// for the compiled form of each input.
TEST("the tokens of Apple's lexer") {
  const char *const accepted[][2] = {
      {"identifier a.1.b", "identifier \"a.1.b\""},
      {"identifier H", "identifier H"},
      {"identifier\"a\"and anchor apple", "identifier a and anchor apple"},
      {"identifier \"a\\\"b\\\"\"", "identifier \"a\\\"b\\\"\""},
      {"identifier \"a\nb\"", "identifier \"a\nb\""},
      {"info[k] = 0x41", "info[k] = A"},
      {"info[k] = 0xAbCd", "info[k] = 0xabcd"},
      {"info[k] = 0x0000", "info[k] = 0x0000"},
      {"info[k] = a.1", "info[k] = \"a.1\""},
      {"info[k] = \"a\" * ", "info[k] = a*"},
      {"info[k] = * \"a\" *", "info[k] ~ a"},
      {"info[k] = \"*a\"", "info[k] = \"*a\""},
      {"always # x\nand never", "always and never"},
      {"always // x\nand never", "always and never"},
      {"/* * / */ always", "always"},
      {"always /*/ */", "always"},
      {"always ;;", "always"},
  };

  for (const auto &entry : accepted) {
    ut::Context context(entry[0]);
    CHECK_EQ(roundTrip(entry[0]), entry[1]);
  }

  CHECK_EQ(roundTrip("designated => always;"), "designated => always\n");

  const char *const rejected[] = {
      // Words of the language, numbers and other characters are no values.
      "identifier true", "identifier 1a", "identifier a-b", "identifier a_b",
      "identifier .a", "identifier a.", "identifier a1.2b", "identifier x/y",
      "identifier 0x41", "info[k] = 1", "info[k] = -1", "platform = 0x10",
      "platform = \"1\"",
      // The only escape is \".
      "identifier \"a\\\\b\"", "identifier \"a\\nb\"",
      "identifier \"a\\\"",
      // An even number of hex digits.
      "info[k] = 0x1", "info[k] = 0x0",
      // Only spaces, tabs and newlines between tokens.
      "anchor\r\napple", "always\x0b and never",
      // A '*' in a comment takes the next character.
      "/***/ always", "/* **/ always", "/*/always",
      // '*' only around the value of '='.
      "info[k] ~ *a", "info[k] ~ a*", "info[k] = **a",
      "always ; and never", "; always", "always , never",
  };

  for (const char *text : rejected) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
    CHECK(!error.empty());
  }
}

// '=', '==' or nothing before the value of identifier, cdhash and
// platform, and '==' for '=' in a match, as csreq on macOS 26 compiles
// them.
TEST("the spellings of equality") {
  const std::string hash = "0123456789abcdef0123456789abcdef01234567";
  const char *const pairs[][2] = {
      {"identifier == foo", "identifier foo"},
      {"identifier = foo", "identifier foo"},
      {"platform 1", "platform = 1"},
      {"platform == 13", "platform = 13"},
      {"info[k] == *a*", "info[k] ~ a"},
      {"info[k] == a*", "info[k] = a*"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  CHECK_EQ(roundTrip("cdhash = H\"" + hash + "\""),
           "cdhash H\"" + hash + "\"");
  CHECK_EQ(roundTrip("cdhash == H\"" + hash + "\""),
           "cdhash H\"" + hash + "\"");
}

// The anchors and certificates of Apple's grammar, as csreq on macOS 26
// compiles them.
TEST("anchors and certificates") {
  const std::string hash = "0123456789abcdef0123456789abcdef01234567";
  const char *const pairs[][2] = {
      {"anchor apple \"name\"", "anchor apple name"},
      {"anchor apple x.y", "anchor apple \"x.y\""},
      {"anchor apple \"\"", "anchor apple \"\""},
      {"anchor generic apple", "anchor apple generic"},
      {"certificate trusted", "anchor trusted"},
      {"anchor [subject.CN] = x", "certificate root[subject.CN] = x"},
      {"anchor[field.1.2.3]", "certificate root[field.1.2.3] /* exists */"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  CHECK_EQ(util::toHex(compileOrFail("anchor apple \"name\"")),
           "fade0c00" "00000018" "00000001"
           "00000012" "00000004" "6e616d65");
  // "- 1" is the root, as -1.
  CHECK_EQ(util::toHex(compileOrFail("certificate - 1 trusted")),
           "fade0c00" "00000014" "00000001" "0000000c" "ffffffff");
  CHECK_EQ(roundTrip("anchor H\"" + hash + "\""),
           "certificate root = H\"" + hash + "\"");

  // A path instead of H"..." stands for the SHA-1 of the file, whatever
  // it has in it (sha1sum of the text).
  const std::string path = ut::tmpDir() + "/not a cert";
  REQUIRE(ut::writeFile(path, "not a cert"));
  const std::string sha1 = "ad0628751291423fa9447e1f61b5a35047a9dbc1";
  CHECK_EQ(roundTrip("anchor = \"" + path + "\""),
           "certificate root = H\"" + sha1 + "\"");
  CHECK_EQ(roundTrip("certificate leaf \"" + path + "\""),
           "certificate leaf = H\"" + sha1 + "\"");

  const std::string rejected[] = {
      "cdhash H\"00\"", "anchor = H\"00\"", "cdhash H\"" + hash + "00\"",
      "cdhash \"" + path + "\"", "anchor = \"" + path + "-missing\"",
      "anchor generic", "anchor apple 1a", "anchor apple leaf",
      "certificate anchor = H\"" + hash + "\"", "cert anchor trusted",
      "certificate leaf",
  };

  for (const std::string &text : rejected) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
    CHECK(!error.empty());
  }
}

// A name in parentheses refers to named code, as csreq on macOS 26
// compiles it.
TEST("named code") {
  CHECK_EQ(util::toHex(compileOrFail("(foo)")),
           "fade0c00" "00000018" "00000001"
           "00000013" "00000003" "666f6f00");

  const char *const pairs[][2] = {
      {"(foo) and (bar)", "(foo) and (bar)"},
      {"! (foo)", "! (foo)"},
      {"((foo))", "(foo)"},
      {"(\"a b\")", "(\"a b\")"},
      {"(a.b)", "(\"a.b\")"},
      {"(\"leaf\")", "(\"leaf\")"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  for (const char *text : {"(foo or bar)", "(leaf)", "(1)", "()"}) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
  }
}

// The fields of a certificate: subject.<name>, field.<OID> or
// extension.<OID>, policy.<OID> and timestamp.<OID>, as csreq on macOS 26
// compiles them.
TEST("the fields of a certificate") {
  CHECK_EQ(util::toHex(compileOrFail("certificate leaf[timestamp.1.2.3]")),
           "fade0c00" "00000020" "00000001"
           "00000016" "00000000" "00000002" "2a030000" // timestamp.1.2.3
           "00000000");                                // exists
  CHECK_EQ(util::toHex(compileOrFail("certificate leaf[extension.1.2.3]")),
           util::toHex(compileOrFail("certificate leaf[field.1.2.3]")));

  const char *const pairs[][2] = {
      {"certificate leaf[timestamp.1.2.3]",
       "certificate leaf[timestamp.1.2.3] /* exists */"},
      {"certificate 1[timestamp.1.2.3] = \"a b\"",
       "certificate 1[timestamp.1.2.3] = \"a b\""},
      {"certificate leaf[extension.1.2.3] = x",
       "certificate leaf[field.1.2.3] = x"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  for (const char *field : {"issuer.CN", "CN", "subject", "SHA1", "serial",
                            "unknown.x"}) {
    const std::string text = std::string("certificate leaf[") + field + "]";
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
    CHECK_EQ(error, std::string(field) + ": unrecognized certificate field");
  }
}

// Matches on dates: "timestamp" and a GeneralizedTime, in seconds since
// 2001 as a 64-bit number. The texts and bytes are those of csreq on macOS
// 26; a text that is no valid time gives 0, as there.
TEST("timestamps") {
  CHECK_EQ(util::toHex(
               compileOrFail("info[k] = timestamp \"20200101000000Z\"")),
           "fade0c00" "00000024" "00000001"
           "0000000a" "00000001" "6b000000" // info[k]
           "00000009" "0000000023bc1880");  // on 2020-01-01

  const char *const pairs[][2] = {
      {"info[k] = timestamp \"20200101000000Z\"",
       "info[k] = <2020-01-01 00:00:00 +0000>"},
      {"info[k] == timestamp \"20200101000000+0100\"",
       "info[k] = <2019-12-31 23:00:00 +0000>"},
      {"info[k] < timestamp \"20200101000000-0130\"",
       "info[k] < <2020-01-01 01:30:00 +0000>"},
      {"info[k] > timestamp \"19991231235959Z\"",
       "info[k] > <1999-12-31 23:59:59 +0000>"},
      {"info[k] <= timestamp \"20200101000060Z\"",
       "info[k] <= <2020-01-01 00:01:00 +0000>"},
      {"info[k] >= timestamp \"20200101000000+2400\"",
       "info[k] >= <2019-12-31 00:00:00 +0000>"},
      {"certificate leaf[timestamp.1.2.3] = timestamp \"20200101000000Z\"",
       "certificate leaf[timestamp.1.2.3] = <2020-01-01 00:00:00 +0000>"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  for (const char *date : {"20200101000000", "2020-01-01", "20200230000000Z",
                           "20200101240000Z", "20200101000000.5Z",
                           "200101000000Z", ""}) {
    ut::Context context(date);
    CHECK_EQ(roundTrip(std::string("info[k] = timestamp \"") + date + "\""),
             "info[k] = <2001-01-01 00:00:00 +0000>");
  }

  for (const char *text :
       {"info[k] ~ timestamp \"20200101000000Z\"", "info[k] = timestamp x",
        "info[k] = * timestamp \"20200101000000Z\"", "info[k] = timestamp"}) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
  }

  // The text of other times, from requirements that csreq -t printed.
  const struct {
    int64_t seconds;
    const char *text;
  } times[] = {
      {-1, "<2000-12-31 23:59:59 +0000>"},
      {-63113904000, "<0001-01-03 00:00:00 +0000>"},
      {-63145612800, "<0000-01-02 00:00:00 +0000>"},
      {-75736684800, "<-0399-01-06 00:00:00 +0000>"},
      {-100000000000, "<-1168-02-27 14:13:20 +0000>"},
      {-13197686400, "<1582-10-04 00:00:00 +0000>"},
      {-13197600000, "<1582-10-15 00:00:00 +0000>"},
      {252423993600, "<10000-01-01 00:00:00 +0000>"},
      {100000000000000, "<3170874-11-07 09:46:40 +0000>"},
      {-100000000000000, "<-3166808-03-08 14:13:20 +0000>"},
      {1000000000000000, "<>"},
      {-1000000000000000, "<>"},
  };

  for (const auto &time : times) {
    ut::Context context(time.text);
    util::Bytes blob;
    util::appendBE32(blob, 0xfade0c00);
    util::appendBE32(blob, 36);
    util::appendBE32(blob, 1);
    util::appendBE32(blob, 10); // info[k]
    util::appendBE32(blob, 1);
    util::appendBE32(blob, 0x6b000000);
    util::appendBE32(blob, 9); // on
    util::appendBE64(blob, static_cast<uint64_t>(time.seconds));
    std::string text, error;
    REQUIRE(requirements::decompile(blob, text, error));
    CHECK_EQ(text, std::string("info[k] = ") + time.text);
  }
}

// Requirement sets as csreq on macOS 26 compiles them: ordered by type,
// a later requirement of a type replaces an earlier one, and a number is a
// type too.
TEST("requirement sets") {
  CHECK_EQ(util::toHex(compileOrFail(
               "designated => identifier a host => anchor apple")),
           "fade0c01" "00000044" "00000002"
           "00000001" "0000001c" "00000003" "0000002c"
           "fade0c00" "00000010" "00000001" "00000003"
           "fade0c00" "00000018" "00000001" "00000002" "00000001"
           "61000000");

  const char *const pairs[][2] = {
      {"designated => always designated => never designated => identifier a",
       "designated => identifier a\n"},
      {"plugin => always library => never designated => identifier a "
       "guest => always host => never",
       "host => never\nguest => always\ndesignated => identifier a\n"
       "library => never\nplugin => always\n"},
      {"5 => always 1 => never", "host => never\nplugin => always\n"},
      {"0 => always", "invalid => always\n"},
      {"6 => always", "/*unknown type*/ 6 => always\n"},
      {"4294967295 => always", "/*unknown type*/ -1 => always\n"},
      {"/*unknown type*/ 6 => always", "/*unknown type*/ 6 => always\n"},
  };

  for (const auto &pair : pairs) {
    ut::Context context(pair[0]);
    CHECK_EQ(roundTrip(pair[0]), pair[1]);
  }

  for (const char *text : {"-1 => always", "invalid => always",
                           "0x3 => always", "designated =>",
                           "designated => always host =>"}) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
  }
}

TEST("text that does not compile") {
  const char *texts[] = {
      "",         "identifier",        "anchor apple and",
      "(always",  "certificate leaf[", "cdhash \"x\"",
      "bogus",    "designated anchor", "always \"x",
      "designated => always nonsense => always",
      "certificate leaf[field.1.2.x] exists",
  };

  for (const char *text : texts) {
    ut::Context context(text);
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
    CHECK(!error.empty());
  }
}

// Apple's decompiler prints "absent " with a trailing space and the platform
// as a signed number (csreq -t on macOS 26). Apple prints the trusted root
// as "certificate roottrusted" (no space); this prints "certificate root
// trusted", which compiles to the same operation.
TEST("the text of the decompiler") {
  CHECK_EQ(roundTrip("info[x] absent and always"),
           "info[x] absent  and always");
  CHECK_EQ(roundTrip("platform = 4294967295"), "platform = -1");
  CHECK_EQ(roundTrip("certificate root trusted"), "certificate root trusted");
  CHECK_EQ(roundTrip("certificate -1 trusted"), "certificate root trusted");
  CHECK_EQ(roundTrip("anchor trusted"), "anchor trusted");
  CHECK_EQ(util::toHex(compileOrFail(roundTrip("certificate root trusted"))),
           util::toHex(compileOrFail("certificate root trusted")));
}

// Apple's csreq accepts at least 5000 levels. The limit here is lower so
// that the recursion of the parser, the decompiler and the evaluation stays
// small. Each of '(', '!', 'and' and 'or' counts as a level.
TEST("nesting") {
  const auto repeat = [](const std::string &text, int count) {
    std::string result;

    for (int i = 0; i < count; ++i)
      result += text;

    return result;
  };
  const std::string chain = "always" + repeat(" and always", 1000);
  CHECK_EQ(roundTrip(chain), chain);
  const std::string nots = repeat("! ", 1000) + "always";
  CHECK_EQ(roundTrip(nots), nots);
  CHECK_EQ(roundTrip(repeat("(", 1000) + "always" + repeat(")", 1000)),
           "always");

  const std::string texts[] = {
      "always" + repeat(" and always", 1100),
      "always" + repeat(" or never", 1100),
      repeat("! ", 1100) + "always",
      repeat("(", 1100) + "always" + repeat(")", 1100),
      repeat("(", 600) + "always" + repeat(" or never)", 600) +
          repeat(" and always", 600),
  };

  for (const std::string &text : texts) {
    ut::Context context(text.substr(0, 20));
    util::Bytes blob;
    std::string error;
    CHECK(!requirements::compile(text, blob, error));
    CHECK_EQ(error, "the requirement is nested too deeply");
  }
}

TEST("evaluation") {
  requirements::Context context;
  context.identifier = "com.example.tool";
  REQUIRE(util::fromHex("0102030405060708090a0b0c0d0e0f1011121314",
                        context.cdHash));

  requirements::Certificate leaf, intermediate, root;
  leaf.der = util::toBytes("leaf");
  leaf.subject["CN"] = "Developer ID Application: Example (ABCDE12345)";
  leaf.subject["OU"] = "ABCDE12345";
  leaf.extensions.insert("1.2.840.113635.100.6.1.13");
  intermediate.der = util::toBytes("intermediate");
  intermediate.extensions.insert("1.2.840.113635.100.6.2.6");
  root.der = util::toBytes("root");
  context.certificates = {leaf, intermediate, root};

  plist::Value info = plist::makeDict();
  info.set("CFBundleVersion", plist::makeString("12"));
  context.infoPlist = &info;
  plist::Value entitlements = plist::makeDict();
  entitlements.set("com.apple.security.get-task-allow",
                   plist::makeBoolean(true));
  context.entitlements = &entitlements;
  context.platform = 1;

  CHECK(satisfies("identifier \"com.example.tool\"", context));
  CHECK(!satisfies("identifier \"com.example\"", context));
  CHECK(satisfies("cdhash H\"0102030405060708090a0b0c0d0e0f1011121314\"",
                  context));
  CHECK(satisfies("certificate leaf[subject.OU] = ABCDE12345 and "
                  "certificate 1[field.1.2.840.113635.100.6.2.6] and "
                  "certificate leaf[field.1.2.840.113635.100.6.1.13]",
                  context));
  CHECK(!satisfies("certificate leaf[field.1.2.840.113635.100.6.2.6]",
                   context));
  // In Apple's grammar, '*' is a token of its own; in quotes it is a
  // character.
  CHECK(satisfies("certificate leaf[subject.CN] = \"Developer ID\"*",
                  context));
  CHECK(!satisfies("certificate leaf[subject.CN] = \"Developer ID*\"",
                   context));
  CHECK(satisfies("certificate leaf[subject.CN] = *\"ID Application\"*",
                  context));
  CHECK(satisfies("certificate root = H\"" +
                      util::toHex(crypto::hash(crypto::SHA1,
                                               util::toBytes("root"))) +
                      "\"",
                  context));
  CHECK(!satisfies("anchor apple generic", context));
  CHECK(satisfies("info[CFBundleVersion] = \"12\" and "
                  "entitlement[\"com.apple.security.get-task-allow\"] and "
                  "platform = 1",
                  context));
  CHECK(satisfies("info[Missing] absent and ! notarized", context));
  CHECK(!satisfies("certificate 5[subject.CN] exists", context));
}

// The results of Apple's codesign on macOS 26 for an app with this
// Info.plist, which has "certificate" requirements only where it is signed
// with a certificate.
TEST("matches on the values of property lists") {
  plist::Value info;
  REQUIRE(plist::parse(
      "<plist><dict><key>Num</key><integer>10</integer><key>T</key><true/>"
      "<key>F</key><false/><key>Str</key><string>10</string>"
      "<key>Empty</key><string></string><key>Ver</key><string>1.10</string>"
      "<key>Real</key><real>1.5</real><key>Data</key><data>YWI=</data>"
      "<key>Date</key><date>2020-01-01T00:00:00Z</date><key>Arr</key><array>"
      "<string>a</string><string>b</string></array><key>ArrN</key><array>"
      "<integer>1</integer></array><key>Dict</key><dict><key>k</key>"
      "<string>v</string></dict></dict></plist>",
      info));
  requirements::Context context;
  context.infoPlist = &info;

  for (const char *text :
       {"info[Num] exists", "info[T] exists", "info[Missing] absent",
        "info[Str] >= \"9\"", "info[Str] = \"10\"", "info[Arr] = \"b\"",
        "info[Arr] exists", "info[Arr] >= \"a\"", "info[Arr] = *\"b\"*",
        "info[Ver] >= \"1.9\"", "info[Ver] < \"1.10.00\"",
        "info[Date] exists", "info[Dict] exists", "info[Empty] exists",
        "info[Empty] = \"\"", "info[Str] >= \"010\"",
        "info[Str] <= \"010\"", "info[Str] < \"18446744073709551627\"",
        "info[Date] = timestamp \"20200101000000Z\"",
        "info[Date] >= timestamp \"20200101000000Z\"",
        "info[Date] > timestamp \"20190101000000Z\"", "! info[F] exists",
        "! info[T] = \"true\"", "entitlement[x] absent"}) {
    ut::Context name(text);
    CHECK(satisfies(text, context));
  }

  for (const char *text :
       {"info[F] exists", "info[Missing] exists", "info[F] absent",
        "info[T] absent", "info[Arr] absent", "info[Num] = \"10\"",
        "info[Num] >= \"9\"", "info[Num] < \"9\"", "info[T] = \"true\"",
        "info[T] = \"1\"", "info[T] >= \"1\"", "info[Arr] = \"c\"",
        "info[ArrN] = \"1\"", "info[Ver] < \"1.9\"",
        "info[Ver] > \"1.10.0\"", "info[Ver] >= \"1.10a\"",
        "info[Real] = \"1.5\"", "info[Date] = \"2020-01-01\"",
        "info[Dict] = \"v\"", "info[Data] = \"ab\"", "info[Str] > \"010\"",
        "info[Str] > \"18446744073709551626\"", "info[Str] = \"10000\"*",
        "info[Str] = *\"\"*", "info[Str] = \"\"*", "info[Str] = *\"\"",
        "info[Empty] = *\"\"*", "info[Empty] = \"\"*",
        "info[Date] > timestamp \"20200101000000Z\"",
        "info[Date] < timestamp \"20190101000000Z\""}) {
    ut::Context name(text);
    CHECK(!satisfies(text, context));
  }
}

TEST("absent certificates and attributes") {
  // Without the certificate, "absent" is false as well: a requirement that
  // rules out an extension must not accept ad hoc code. As with Apple's
  // codesign on macOS 26, date fields are the exception.
  requirements::Context context;

  for (const char *text :
       {"certificate leaf[subject.CN] absent",
        "certificate 3[subject.CN] absent",
        "certificate leaf[field.1.2.3] absent",
        "certificate leaf[policy.1.2.3] absent"}) {
    ut::Context name(text);
    CHECK(!satisfies(text, context));
  }

  CHECK(satisfies("certificate leaf[timestamp.1.2.3] absent", context));

  requirements::Certificate leaf;
  leaf.subject["CN"] = "Example";
  leaf.extensions = {"1.2.4", "1.2.5"};
  leaf.extensionTexts["1.2.4"] = "20200101000000Z";
  leaf.extensionTexts["1.2.5"] = "text";
  context.certificates = {leaf};

  for (const char *text :
       {"certificate leaf[field.1.2.3] absent",
        "certificate leaf[policy.1.2.3] absent",
        "certificate leaf[timestamp.1.2.4] exists",
        "certificate leaf[timestamp.1.2.4] < timestamp \"20210101000000Z\"",
        "certificate leaf[timestamp.1.2.5] absent",
        "certificate leaf[subject.CN] >= \"Ex\""}) {
    ut::Context name(text);
    CHECK(satisfies(text, context));
  }

  for (const char *text :
       {"certificate leaf[subject.CN] absent",
        "certificate leaf[subject.O] absent",
        "certificate 5[subject.CN] absent", "certificate 5[field.1.2.3] absent",
        "certificate leaf[field.1.2.4] absent",
        "certificate leaf[field.1.2.4] = \"x\"",
        "certificate leaf[timestamp.1.2.4] absent",
        "certificate leaf[timestamp.1.2.5] exists",
        "certificate leaf[timestamp.1.2.4] > timestamp \"20210101000000Z\""}) {
    ut::Context name(text);
    CHECK(!satisfies(text, context));
  }
}

TEST("anchor apple") {
  std::string der;
  REQUIRE(util::decodeBase64(AppleRootCA, der));
  requirements::Certificate leaf, issuer, root;
  leaf.extensions.insert("1.2.840.113635.100.6.22");
  issuer.subject["CN"] = "Apple Code Signing Certification Authority";
  issuer.subject["O"] = "Apple Inc.";
  root.der = util::toBytes(der);
  requirements::Context context;
  context.certificates = {leaf, issuer, root};
  CHECK(satisfies("anchor apple", context));
  CHECK(satisfies("anchor apple generic", context));

  // The certificate of a developer: below Apple's root, but not Apple.
  requirements::Certificate developer, developerCA;
  developer.subject["CN"] = "Developer ID Application: Example (ABCDE12345)";
  developer.extensions.insert("1.2.840.113635.100.6.1.13");
  developerCA.subject["CN"] = "Developer ID Certification Authority";
  developerCA.subject["O"] = "Apple Inc.";
  context.certificates = {developer, developerCA, root};
  CHECK(!satisfies("anchor apple", context));
  CHECK(satisfies("anchor apple generic", context));

  context.certificates = {developer, issuer, root};
  CHECK(!satisfies("anchor apple", context));
  context.certificates = {leaf, developerCA, root};
  CHECK(!satisfies("anchor apple", context));
  requirements::Certificate other = issuer;
  other.subject["O"] = "Example";
  context.certificates = {leaf, other, root};
  CHECK(!satisfies("anchor apple", context));
  context.certificates = {leaf, issuer, issuer};
  CHECK(!satisfies("anchor apple", context));
  context.certificates = {root};
  CHECK(!satisfies("anchor apple", context));
  context.certificates.clear();
  CHECK(!satisfies("anchor apple", context));
  CHECK(!satisfies("anchor apple generic", context));
}
