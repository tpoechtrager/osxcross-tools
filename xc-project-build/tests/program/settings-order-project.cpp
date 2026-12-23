/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/



// -showBuildSettings of the settings-order project: how the lines of an
// .xcconfig file combine, quoting of values, references and modifiers. The
// expected values are those that Apple's xcodebuild 26.6 printed for it.

#include <string>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/test.h"

namespace {

harness::SettingsResult showOrder(
    const std::vector<std::string> &args = std::vector<std::string>()) {
  std::vector<std::string> all = {"-project", "settings-order.xcodeproj",
                                  "-target", "settings-order",
                                  "-configuration", "Debug"};
  all.insert(all.end(), args.begin(), args.end());
  return harness::showBuildSettings("settings-order", all);
}

} // unnamed namespace

TEST("settings-order: lines of one file and conditions") {
  const harness::SettingsResult r = showOrder();
  REQUIRE(r.run.exitCode == 0);
  // $(inherited) continues with the line before it in the same file.
  CHECK_EQ(r.get("A1"), "one two");
  // The later line wins, also if the earlier one is more specific.
  CHECK_EQ(r.get("B1"), "plain");
  CHECK_EQ(r.get("D1"), "base");
  // [sdk=macosx*] applies; [arch=...] does not in -showBuildSettings, and
  // a comma in the brackets never matches.
  CHECK_EQ(r.get("C3"), "sdk-only");
  CHECK_EQ(r.get("F4"), "sdk-star");
  for (const char *name : {"C1", "C2", "F1", "F2", "F3"})
    CHECK_EQ(r.get(name), "<undefined>");
}

TEST("settings-order: -arch does not apply [arch=...] either") {
  for (const char *arch : {"x86_64", "arm64"}) {
    const harness::SettingsResult r = showOrder({"-arch", arch});
    CHECK_EQ(r.get("B1"), "plain");
    CHECK_EQ(r.get("D1"), "base");
    CHECK_EQ(r.get("C1"), "<undefined>");
  }
}

TEST("settings-order: values") {
  const harness::SettingsResult r = showOrder();
  // A trailing semicolon goes, // starts a comment, outer spaces go.
  CHECK_EQ(r.get("E1"), "value");
  CHECK_EQ(r.get("E2"), "http:");
  CHECK_EQ(r.get("E3"), "spaced   value");
  // A reference to its own setting is empty; a cycle, an unterminated $(
  // are not listed.
  CHECK_EQ(r.get("G1"), " self");
  for (const char *name : {"G2", "G3", "J2"})
    CHECK_EQ(r.get(name), "<undefined>");
  CHECK_EQ(r.get("J1"), "a$b");
  CHECK_EQ(r.get("J3"), "cost: 5$");
  CHECK_EQ(r.get("I1"), "a/b/c.tar.gz a/b/c.tar.gz a/b/c.tar.gzx");
  CHECK_EQ(r.get("I2"), "a/b/c.tar.gz");
}

TEST("settings-order: modifiers") {
  const harness::SettingsResult r = showOrder();
  CHECK_EQ(r.get("H_BASE"), "c.tar");
  CHECK_EQ(r.get("H_FILE"), "c.tar.gz");
  CHECK_EQ(r.get("H_DIR"), "a/b/");
  CHECK_EQ(r.get("H_SUFFIX"), ".gz");
  CHECK_EQ(r.get("H_STD"), "a/b/c.tar.gz");
  CHECK_EQ(r.get("H_ID"), "a_b_c_tar_gz");
  CHECK_EQ(r.get("H_C99"), "a_b_c_tar_gz");
  CHECK_EQ(r.get("H_RFC"), "a-b-c-tar-gz");
  CHECK_EQ(r.get("H_CHAIN"), "C.TAR");
  CHECK_EQ(r.get("H_QUOTE"), "a\\ \\\"b\\\"\\ c\\\\d\\ \\'e\\'");
  CHECK_EQ(r.get("H_STD2"), "/a/c");
  CHECK_EQ(r.get("H_DEF"), "x y");
  CHECK_EQ(r.get("H_REL"), "../..");
  CHECK_EQ(r.get("H_UNKNOWN"), "a/b/c.tar.gz");
}

TEST("settings-order: arrays of the project file are joined with spaces") {
  const harness::SettingsResult r = showOrder();
  CHECK_EQ(r.get("OTHER_LDFLAGS"), "-a b c d\"e");
  CHECK_EQ(r.get("OTHER_CFLAGS"),
           "-DB1=\"plain\" -DC1=\"\" -DD1=\"base\" -DF1=\"\" -DF2=\"\" "
           "-DF3=\"\" -DC2=\"\" -DC3=\"sdk-only\" -DF4=\"sdk-star\" "
           "-DA1=\"one two\"");
}
