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

// The POSIX implementation of platform/platform.h.

#include <string>

#include "common/platform/platform.h"
#include "common/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("POSIX paths are not changed") {
  CHECK_EQ(platform::normalizePath("a\\b/c"), "a\\b/c");
  CHECK(platform::isAbsolutePath("/x"));
  CHECK(!platform::isAbsolutePath("x/y"));
  CHECK(!platform::isAbsolutePath("C:/x"));
  CHECK_EQ(platform::getRootLength("/x"), 1u);
  CHECK_EQ(platform::getRootLength("x"), 0u);
}

TEST("the base name and directory name with a root") {
  CHECK_EQ(util::getBaseName("/"), "");
  CHECK_EQ(util::getDirName("/"), "/");
  CHECK_EQ(util::getBaseName("//"), "");
  CHECK_EQ(util::getDirName("//a"), "/");
  CHECK_EQ(util::getBaseName("/a/b//"), "b");
  CHECK_EQ(util::getDirName("/a/b//"), "/a");
  CHECK_EQ(util::getDirName("/a"), "/");
  CHECK_EQ(util::getDirName("a"), ".");
  CHECK_EQ(util::getBaseName("a/b"), "b");
  CHECK_EQ(util::getDirName("a/b"), "a");
}

TEST("appending creates a file and keeps earlier writes") {
  const std::string path = ut::tmpDir() + "/list";
  REQUIRE(platform::writeFile(path, {'a'}, true));
  REQUIRE(platform::writeFile(path, {'b'}, true));
  std::string data;
  REQUIRE(ut::readFile(path, data));
  CHECK_EQ(data, "ab");
  REQUIRE(platform::writeFile(path, {'c'}));
  REQUIRE(ut::readFile(path, data));
  CHECK_EQ(data, "c");
}

TEST("renameFile moves a file and keeps its contents") {
  const std::string path = ut::tmpDir() + "/original";
  const std::string backup = ut::tmpDir() + "/backup";
  REQUIRE(ut::writeFile(path, "old"));
  REQUIRE(platform::renameFile(path, backup));
  CHECK(!ut::pathExists(path));
  std::string data;
  REQUIRE(ut::readFile(backup, data));
  CHECK_EQ(data, "old");
}
