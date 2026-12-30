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

#include "common/base/util/text.h"

#include "test-framework/test.h"

// RFC 4648, section 10.
TEST("base64 test vectors") {
  const char *vectors[][2] = {
      {"", ""},         {"f", "Zg=="},         {"fo", "Zm8="},
      {"foo", "Zm9v"},  {"foob", "Zm9vYg=="},  {"fooba", "Zm9vYmE="},
      {"foobar", "Zm9vYmFy"},
  };

  for (const auto &vector : vectors) {
    ut::Context context(vector[0]);
    CHECK_EQ(util::encodeBase64(vector[0]), vector[1]);
    std::string decoded;
    REQUIRE(util::decodeBase64(vector[1], decoded));
    CHECK_EQ(decoded, vector[0]);
  }
}

TEST("base64 with whitespace, without padding and invalid") {
  std::string out;
  CHECK(util::decodeBase64(" Zm9v\n YmE\t", out));
  CHECK_EQ(out, "fooba");

  out.clear();
  CHECK(util::decodeBase64("/+8=", out));
  CHECK_EQ(out, "\xff\xef");

  out.clear();
  CHECK(!util::decodeBase64("Zm9v!", out));
  CHECK(!util::decodeBase64("Z", out));
  CHECK(!util::decodeBase64("Zg==Zg", out));
}

TEST("UTF-8 of each length") {
  std::string out;
  util::appendUTF8(out, 'A');
  util::appendUTF8(out, 0xe4);
  util::appendUTF8(out, 0x20ac);
  util::appendUTF8(out, 0x1f600);
  CHECK_EQ(out, "A\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80");
}

TEST("isUTF8 takes the encodings of RFC 3629 only") {
  CHECK(util::isUTF8(""));
  CHECK(util::isUTF8(std::string("a\0b", 3)));
  // The first and the last code point of each length, and those around the
  // surrogates.
  CHECK(util::isUTF8("\x7f\xc2\x80\xdf\xbf\xe0\xa0\x80\xef\xbf\xbf"));
  CHECK(util::isUTF8("\xed\x9f\xbf\xee\x80\x80"));
  CHECK(util::isUTF8("\xf0\x90\x80\x80\xf4\x8f\xbf\xbf"));

  for (const char *text :
       {"\x80", "\xc3", "\xc0\xaf", "\xc1\xbf", "\xe0\x9f\xbf",
        "\xed\xa0\x80", "\xf0\x8f\xbf\xbf", "\xf4\x90\x80\x80",
        "\xf5\x80\x80\x80", "\xe2\x82", "\xc3x", "\xff"}) {
    ut::Context context(util::escape(text));
    CHECK(!util::isUTF8(text));
  }
}

TEST("startsWith and endsWith") {
  CHECK(util::startsWith("abc", "ab"));
  CHECK(util::startsWith("abc", "abc"));
  CHECK(util::startsWith("abc", ""));
  CHECK(util::startsWith("", ""));
  CHECK(!util::startsWith("abc", "abcd"));
  CHECK(!util::startsWith("abc", "bc"));
  CHECK(!util::startsWith("", "a"));
  CHECK(!util::startsWith("abc", "AB"));

  CHECK(util::endsWith("abc", "bc"));
  CHECK(util::endsWith("abc", "abc"));
  CHECK(util::endsWith("abc", ""));
  CHECK(util::endsWith("", ""));
  CHECK(!util::endsWith("abc", "xabc"));
  CHECK(!util::endsWith("abc", "ab"));
  CHECK(!util::endsWith("", "a"));
  CHECK(!util::endsWith("abc", "BC"));
  CHECK(util::endsWith(std::string("a\0b", 3), std::string("\0b", 2)));
}

TEST("trimSpace removes space, tab, CR and LF at both ends") {
  CHECK_EQ(util::trimSpace(""), "");
  CHECK_EQ(util::trimSpace("abc"), "abc");
  CHECK_EQ(util::trimSpace(" \t\r\nabc\n\r\t "), "abc");
  CHECK_EQ(util::trimSpace("  a b\tc  "), "a b\tc");
  CHECK_EQ(util::trimSpace(" \t\r\n"), "");
  CHECK_EQ(util::trimSpace("a"), "a");
  // Vertical tab, form feed and bytes of 0x80 and above are not space.
  CHECK_EQ(util::trimSpace("\v\fa\f\v"), "\v\fa\f\v");
  CHECK_EQ(util::trimSpace("\xc2\xa0x\xc2\xa0"), "\xc2\xa0x\xc2\xa0");
  CHECK_EQ(util::trimSpace(std::string(" a\0b ", 5)), std::string("a\0b", 3));
}

TEST("trimBlanks removes space and tab only") {
  CHECK_EQ(util::trimBlanks(""), "");
  CHECK_EQ(util::trimBlanks(" \t abc \t "), "abc");
  CHECK_EQ(util::trimBlanks(" \t "), "");
  CHECK_EQ(util::trimBlanks("a b"), "a b");
  CHECK_EQ(util::trimBlanks("\r\n a \r\n"), "\r\n a \r\n");
  CHECK_EQ(util::trimBlanks(" \na\n "), "\na\n");
}

TEST("asciiLower changes A to Z only") {
  CHECK_EQ(util::asciiLower(""), "");
  CHECK_EQ(util::asciiLower("ABCxyzXYZ"), "abcxyzxyz");
  CHECK_EQ(util::asciiLower("A-Z@[`{09"), "a-z@[`{09");
  CHECK_EQ(util::asciiLower("\xc3\x84\xff"), "\xc3\x84\xff");
  CHECK_EQ(util::asciiLower(std::string("A\0B", 3)), std::string("a\0b", 3));
}

TEST("util::escape writes control characters and backslashes in hexadecimal") {
  CHECK_EQ(util::escape("plain name.txt"), std::string("plain name.txt"));
  CHECK_EQ(util::escape("a\tb"), std::string("a\\x09b"));
  CHECK_EQ(util::escape("a\nb\rc"), std::string("a\\x0ab\\x0dc"));
  CHECK_EQ(util::escape("a\\b"), std::string("a\\\\b"));
  CHECK_EQ(util::escape(std::string("a\0b", 3)), std::string("a\\x00b"));
  CHECK_EQ(util::escape("\x7f"), std::string("\\x7f"));
  // Bytes of UTF-8 are not control characters.
  CHECK_EQ(util::escape("caf\xc3\xa9"), std::string("caf\xc3\xa9"));
}

TEST("toSentence starts in upper case and ends with a period") {
  CHECK_EQ(util::toSentence("bad value"), "Bad value.");
  CHECK_EQ(util::toSentence("\"x\" is new."), "\"x\" is new.");
  CHECK_EQ(util::toSentence("failed (why)"), "Failed (why)");
  CHECK_EQ(util::toSentence(""), "");
}

TEST("scaleDecimal is UINT64_MAX only for what does not fit") {
  const auto scale = [](const char *text, uint64_t factor) {
    uint64_t result = 0;
    REQUIRE(util::scaleDecimal(text, factor, result));
    return result;
  };

  CHECK_EQ(scale("15", UINT64_C(1) << 60), UINT64_C(17293822569102704640));
  CHECK_EQ(scale("16", UINT64_C(1) << 60), UINT64_MAX);
  CHECK_EQ(scale("10", UINT64_MAX / 10), UINT64_MAX - 5);
  CHECK_EQ(scale("10.6", UINT64_MAX / 10), UINT64_MAX);
  CHECK_EQ(scale("10", 0), 0u);
}

TEST("clean() keeps printable UTF-8 and replaces the rest by '?'") {
  CHECK_EQ(util::clean("a b\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80"),
           "a b\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80");
  // Controls, C1 controls, the direction marks and overrides, U+FFFE.
  CHECK_EQ(util::clean(std::string("a\0b\nc\x7f", 6)), "a?b?c?");
  CHECK_EQ(util::clean("\xc2\x85\xe2\x80\x8e\xe2\x80\xae\xe2\x81\xa6"
                       "\xef\xbf\xbe"),
           "?????");
  // Bytes that are no UTF-8, one '?' each.
  CHECK_EQ(util::clean("\xff\xc3(\xe2\x82"), "?\?(??");
}
