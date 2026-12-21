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

#include "sign/identifier.h"

#include "test-framework/test.h"

// The names and identifiers that Apple's codesign gave on macOS 26 (the
// measurements of the first ad-hoc codesign of OSXCross and of
// macos-check.sh), and some that follow from the comments of
// DiskRep::canonicalIdentifier() in Apple's Security-61901.120.67.
TEST("canonical names") {
  const char *cases[][2] = {
      {"tool", "tool"},
      {"libfoo.dylib", "libfoo"},
      {"a.b.c", "a.b"},
      {"tool.1", "tool.1"},
      {"tool-1.2", "tool-1"},
      {"x.", "x."},
      {"Plugin.bundle", "Plugin"},
      {"macos10.11.4", "macos10"},
      {"x86_64-apple-macos10.13", "x86_64-apple-macos10"},
      // From the comments.
      {"tool.1.2", "tool.1"},
      {"lib.1.dylib", "lib.1"},
      {"10.13", "10.13"},
      {".hidden", ""},
  };

  for (const auto &c : cases) {
    ut::Context context(c[0]);
    CHECK_EQ(sign::getCanonicalName(c[0]), c[1]);
  }
}

TEST("derived identifiers") {
  util::Bytes uuid = util::toBytes("UUID");
  uuid.resize(20, 0xaa);
  const std::string suffix = "-55554944" + std::string(32, 'a');
  CHECK_EQ(sign::deriveIdentifier("tool", "", util::Bytes(), uuid),
           "tool" + suffix);
  CHECK_EQ(sign::deriveIdentifier("tool", "com.example.", util::Bytes(),
                                  uuid),
           "com.example.tool");
  CHECK_EQ(sign::deriveIdentifier("libfoo.1.dylib", "", util::Bytes(), uuid),
           "libfoo.1");
  CHECK_EQ(sign::deriveIdentifier("tool", "", util::Bytes(), util::Bytes()),
           "tool");

  const std::string info =
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
      "<string>org.example.app</string></dict></plist>";
  CHECK_EQ(sign::deriveIdentifier("tool", "com.x.", util::toBytes(info), uuid),
           "org.example.app");
  CHECK_EQ(sign::deriveIdentifier("tool.x", "", util::toBytes("junk"), uuid),
           "tool" + suffix);

  // Apple's codesign on macOS 26 took the first of two Info.plists, or
  // one followed by text, in __info_plist.
  const std::string second =
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
      "<string>org.example.second</string></dict></plist>";
  CHECK_EQ(sign::deriveIdentifier("tool", "", util::toBytes(info + second),
                                  uuid),
           "org.example.app");
  CHECK_EQ(sign::deriveIdentifier("tool", "", util::toBytes(info + "junk\n"),
                                  uuid),
           "org.example.app");
  plist::Value value;
  CHECK(!sign::parseInfoPlistSection(util::toBytes("junk</plist>"), value));
}
