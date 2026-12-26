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

// Shell patterns (base/util/glob.h), checked against fnmatch().

#include <string>
#include <vector>

#include <fnmatch.h>

#include "common/base/util/glob.h"
#include "test-framework/test.h"

TEST("glob patterns") {
  CHECK(util::matchGlob("*.h", "a.h"));
  CHECK(!util::matchGlob("*.h", "a.hh"));
  CHECK(util::matchGlob("*", ""));
  CHECK(util::matchGlob("*", ".hidden"));
  CHECK(util::matchGlob("a?c", "abc"));
  CHECK(!util::matchGlob("a?c", "ac"));
  CHECK(util::matchGlob("[a-c]x", "bx"));
  CHECK(util::matchGlob("[!a-c]x", "dx"));
  CHECK(!util::matchGlob("[!a-c]x", "bx"));
  CHECK(util::matchGlob("[]]", "]"));
  CHECK(util::matchGlob("\\*", "*"));
  CHECK(!util::matchGlob("\\*", "a"));
  CHECK(util::matchGlob("[[:digit:]]*", "1a"));
  CHECK(util::matchGlob("*/x", "a/b/x"));
}

// The results of fnmatch() of macOS 26, where glibc differs.
TEST("glob patterns that are not complete") {
  const struct {
    const char *pattern;
    const char *name;
    bool matches;
  } cases[] = {
      {"[", "[", false},        {"[a", "[a", false},    {"[a", "a", false},
      {"*[", "[", false},       {"*[a", "[a", false},   {"a[", "a[", false},
      {"[!", "a", false},       {"[]", "[]", false},    {"[a-", "a", false},
      {"[[:alpha:]", "a", false},
      {"[[:alpha:]", "[a", false},
      {"\\", "\\", true},       {"\\", "", false},      {"\\", "a", false},
      {"a\\", "a\\", true},     {"a\\", "a", false},    {"*\\", "ab\\", true},
      {"*\\", "ab", false},     {"[a]\\", "a\\", true},
  };

  for (const auto &test : cases) {
    ut::Context context(std::string(test.pattern) + " " + test.name);
    CHECK_EQ(util::matchGlob(test.pattern, test.name), test.matches);
#ifdef __APPLE__
    // macOS 27.3 returns an error for incomplete patterns, also where macOS 26
    // matched a backslash at the end.
    const int result = fnmatch(test.pattern, test.name, 0);

    if (result == 0 || result == FNM_NOMATCH)
      CHECK_EQ(result == 0, test.matches);
#endif
  }
}

// The same results as the fnmatch() of the system, for all combinations of
// some pieces of patterns and names.
TEST("glob patterns match fnmatch") {
  const char *const pieces[] = {
    "a",    "b",    "*",     "?",    "[ab]",       "[!a]", "[^a]",
    "[a-b]", "[]a]", "[[:alpha:]]", "\\*", "\\a", "]",    ".",
    "/",    "[!]a]", "[b-a]",
#ifdef __APPLE__
    "[",    "[a",
#endif
  };
  const char *const names[] = {"",   "a",   "b",   "ab",  "ba", "aa",
                               "abc", "a.b", ".a",  "a/b", "*",  "]",
                               "[",  "A",   "1",   "a*",  "\\"};
  std::vector<std::string> patterns;
  const size_t count = sizeof(pieces) / sizeof(pieces[0]);

  for (size_t i = 0; i < count; ++i) {
    patterns.push_back(pieces[i]);

    for (size_t j = 0; j < count; ++j) {
      patterns.push_back(std::string(pieces[i]) + pieces[j]);

      for (size_t k = 0; k < count; k += 2)
        patterns.push_back(std::string(pieces[i]) + pieces[j] + pieces[k]);
    }
  }

  for (const std::string &pattern : patterns) {
    for (const char *name : names) {
      ut::Context context(pattern + " " + name);
      CHECK_EQ(util::matchGlob(pattern, name),
               fnmatch(pattern.c_str(), name, 0) == 0);
    }
  }
}
