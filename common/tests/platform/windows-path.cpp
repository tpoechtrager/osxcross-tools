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

// The rules of Windows paths (platform/windows-path.h), as strings. They run
// on every system.

#include <string>

#include "common/platform/windows-path.h"
#include "test-framework/test.h"

TEST("Windows paths are normalized to '/'") {
  using platform::windows::normalizePath;
  CHECK_EQ(normalizePath("C:\\x\\y"), "C:/x/y");
  CHECK_EQ(normalizePath("C:/x\\y"), "C:/x/y");
  CHECK_EQ(normalizePath("\\\\srv\\share\\x"), "//srv/share/x");
  CHECK_EQ(normalizePath("\\\\?\\C:\\x"), "C:/x");
  CHECK_EQ(normalizePath("\\\\?\\UNC\\srv\\share\\x"), "//srv/share/x");
  CHECK_EQ(normalizePath("a\\b"), "a/b");
  CHECK_EQ(normalizePath(""), "");
  CHECK_EQ(normalizePath("\\\\?\\Volume{1}\\x"), "//?/Volume{1}/x");
}

TEST("the root of a Windows path") {
  using platform::windows::getRootLength;
  using platform::windows::isAbsolutePath;
  CHECK_EQ(getRootLength("C:/x"), 3u);
  CHECK_EQ(getRootLength("c:\\x"), 3u);
  CHECK_EQ(getRootLength("C:/"), 3u);
  CHECK_EQ(getRootLength("C:"), 0u);
  CHECK_EQ(getRootLength("C:x"), 0u);
  CHECK_EQ(getRootLength("/x"), 1u);
  CHECK_EQ(getRootLength("//srv/share/x"), 12u);
  CHECK_EQ(getRootLength("//srv/share"), 11u);
  CHECK_EQ(getRootLength("\\\\srv\\share\\x"), 12u);
  CHECK_EQ(getRootLength("x/y"), 0u);
  CHECK_EQ(getRootLength(""), 0u);
  CHECK(isAbsolutePath("C:/x"));
  CHECK(isAbsolutePath("//srv/share/x"));
  CHECK(isAbsolutePath("/x"));
  CHECK(!isAbsolutePath("C:x"));
  CHECK(!isAbsolutePath("x"));
  CHECK(!isAbsolutePath(""));
}
