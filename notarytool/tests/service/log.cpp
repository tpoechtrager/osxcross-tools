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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "service/log.h"

#include "test-framework/test.h"

TEST("secrets are left out of a text") {
  const struct {
    std::vector<std::string> secrets;
    const char *text;
    const char *expected;
  } cases[] = {
      {{"secret"}, "a secret, secretsecret.", "a [hidden], [hidden][hidden]."},
      // Parts of the replacement itself
      {{"hidden"}, "hidden hidden", "[hidden] [hidden]"},
      {{"[hidden]"}, "[hidden]", "[hidden]"},
      {{"d"}, "add", "a[hidden][hidden]"},
      // One in another one, in both orders
      {{"abc", "xabcy"}, "xabcy abc", "[hidden] [hidden]"},
      {{"xabcy", "abc"}, "xabcy abc", "[hidden] [hidden]"},
      {{"abc", "abcdef"}, "abcdef", "[hidden]"},
      // One that starts in another one and ends after it
      {{"abcd", "cdef"}, "-abcdef-", "-[hidden]-"},
      {{}, "text\n", "text"},
  };

  for (const auto &test : cases) {
    ut::Context context(test.text);
    service::Log log(nullptr);

    for (const std::string &secret : test.secrets)
      log.protect(secret);

    CHECK_EQ(log.clean(test.text), test.expected);
  }
}
