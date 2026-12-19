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

// The rules of Windows paths (base/platform/windows-path.h), as strings. They
// run on every system.

#include <string>

#include "common/base/platform/windows-path.h"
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

TEST("native separators and the long path prefix") {
  using namespace platform::windows;
  CHECK_EQ(toNativeSeparators("C:/x/y"), "C:\\x\\y");
  CHECK_EQ(toNativeSeparators("//srv/share/x"), "\\\\srv\\share\\x");
  CHECK_EQ(addLongPathPrefix("C:\\x\\y"), "\\\\?\\C:\\x\\y");
  CHECK_EQ(addLongPathPrefix("\\\\srv\\share\\x"),
           "\\\\?\\UNC\\srv\\share\\x");
  CHECK_EQ(addLongPathPrefix("\\\\?\\C:\\x"), "\\\\?\\C:\\x");
  CHECK_EQ(addLongPathPrefix("x\\y"), "x\\y");
  CHECK_EQ(addLongPathPrefix("\\x"), "\\x");
}

TEST("UTF-8 and UTF-16") {
  using namespace platform::windows;
  const std::string text = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80";
  const std::u16string wide = utf8ToUtf16(text);
  REQUIRE(wide.size() == 5u);
  CHECK_EQ(static_cast<unsigned>(wide[1]), 0xe9u);
  CHECK_EQ(static_cast<unsigned>(wide[2]), 0x20acu);
  CHECK_EQ(static_cast<unsigned>(wide[3]), 0xd83du);
  CHECK_EQ(static_cast<unsigned>(wide[4]), 0xde00u);
  CHECK_EQ(utf16ToUtf8(wide), text);
  CHECK_EQ(utf16ToUtf8(utf8ToUtf16("")), "");

  // Bad bytes and surrogates become U+FFFD.
  const std::u16string bad = utf8ToUtf16("a\xff" "b\xc3" "c\xed\xa0\x80");
  REQUIRE(bad.size() == 6u);
  CHECK_EQ(static_cast<unsigned>(bad[1]), 0xfffdu);
  CHECK_EQ(static_cast<unsigned>(bad[3]), 0xfffdu);
  CHECK_EQ(utf16ToUtf8(std::u16string(1, static_cast<char16_t>(0xd800))),
           "\xef\xbf\xbd");
  // An overlong form of '/'.
  CHECK_EQ(utf8ToUtf16("\xc0\xaf").size(), 2u);
}

TEST("the target of a symbolic link") {
  using platform::windows::resolveLinkTarget;
  CHECK_EQ(resolveLinkTarget("C:/a/b/Current", "A"), "C:/a/b/A");
  CHECK_EQ(resolveLinkTarget("C:/a/b/Lib", "Versions/Current/Lib"),
           "C:/a/b/Versions/Current/Lib");
  CHECK_EQ(resolveLinkTarget("C:/a/b/Lib", "../c/./d"), "C:/a/c/d");
  CHECK_EQ(resolveLinkTarget("C:/a/b/Lib", "../../../x"), "C:/x");
  CHECK_EQ(resolveLinkTarget("C:/a/b", "C:/x/../y"), "C:/y");
  CHECK_EQ(resolveLinkTarget("C:/a/b", "/x"), "/x");
  CHECK_EQ(resolveLinkTarget("//srv/share/a/l", "../b"), "//srv/share/b");
  CHECK_EQ(resolveLinkTarget("a/b/l", "../c"), "a/c");
  CHECK_EQ(resolveLinkTarget("l", "x"), "x");
  CHECK_EQ(resolveLinkTarget("a/l", "../../x"), "../x");
  CHECK_EQ(resolveLinkTarget("a/l", ".."), ".");
  CHECK_EQ(resolveLinkTarget("C:/a/l", "x/"), "C:/a/x");
}
