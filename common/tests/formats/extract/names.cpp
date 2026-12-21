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

#include "common/formats/extract/names.h"

#include "test-framework/test.h"

TEST("splitName accepts relative paths and drops ./ and a trailing slash") {
  const struct {
    const char *name;
    const char *joined;
  } cases[] = {{"a", "a"},       {"a/b", "a/b"},     {"./a", "a"},
               {".//a/b/", "a/b"}, {"a/b/", "a/b"},  {"a\\b:c", "a\\b:c"},
               {".", ""},        {"./", ""},         {"", ""}};

  for (const auto &c : cases) {
    ut::Context context(c.name);
    std::vector<std::string> parts;
    std::string error;
    REQUIRE(unpack::splitName(c.name, parts, error));
    CHECK_EQ(unpack::joinName(parts, parts.size()), c.joined);
  }
}

TEST("splitName refuses names that could leave the directory") {
  const struct {
    std::string name;
    const char *error;
  } cases[] = {
      {"/a", "the name is an absolute path"},
      {"a/../b", "the name has a '..' component"},
      {"..", "the name has a '..' component"},
      {"a//b", "the name has an empty component"},
      {"a/./b", "the name has a '.' component"},
      {std::string("a\0b", 3), "the name has a NUL character"},
      {std::string(256, 'x'),
       "the name has a component of more than 255 bytes"},
  };

  for (const auto &c : cases) {
    ut::Context context(c.error);
    std::vector<std::string> parts;
    std::string error;
    CHECK(!unpack::splitName(c.name, parts, error));
    CHECK_EQ(error, c.error);
  }

  std::vector<std::string> parts;
  std::string error;
  CHECK(unpack::splitName(std::string(255, 'x'), parts, error));
}

TEST("joinName and isSelectedBy") {
  const std::vector<std::string> parts = {"a", "b", "c"};
  CHECK_EQ(unpack::joinName(parts, 2), "a/b");
  CHECK_EQ(unpack::joinName(parts, 9), "a/b/c");
  CHECK(unpack::isSelectedBy("a", "a"));
  CHECK(unpack::isSelectedBy("a", "a/b"));
  CHECK(!unpack::isSelectedBy("a", "ab"));
  CHECK(!unpack::isSelectedBy("a/b", "a"));
  CHECK(unpack::isSelectedBy("", "anything"));
}
