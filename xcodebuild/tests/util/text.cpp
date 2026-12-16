/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/

#include "common/util/text.h"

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
