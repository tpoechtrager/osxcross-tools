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


// Assignments and conditions (src/settings/assignment.h).

#include <string>

#include "settings/assignment.h"
#include "test-framework/test.h"

namespace {

std::string key(const std::string &text) {
  settings::Assignment assignment;

  if (!settings::parseKey(text, assignment))
    return "invalid";

  std::string out = assignment.name;

  for (const settings::Condition &condition : assignment.conditions)
    out += "[" + condition.parameter + "=" + condition.pattern + "]";

  return out;
}

} // unnamed namespace

TEST("setting names") {
  CHECK(settings::isSettingName("OTHER_LDFLAGS"));
  CHECK(settings::isSettingName("_private1"));
  CHECK(settings::isSettingName("arch"));
  CHECK(!settings::isSettingName(""));
  CHECK(!settings::isSettingName("1ABC"));
  CHECK(!settings::isSettingName("A-B"));
  CHECK(!settings::isSettingName("A B"));
}

TEST("keys with conditions") {
  CHECK_EQ(key("OTHER_LDFLAGS"), "OTHER_LDFLAGS");
  CHECK_EQ(key(" A "), "A");
  CHECK_EQ(key("A[arch=x86_64]"), "A[arch=x86_64]");
  CHECK_EQ(key("A[sdk=macosx*][arch=arm64]"), "A[sdk=macosx*][arch=arm64]");
  // The comma belongs to the pattern, see "conditions with a comma".
  CHECK_EQ(key("A[sdk=macosx*,arch=arm64]"), "A[sdk=macosx*,arch=arm64]");
  CHECK_EQ(key("A [ sdk = macosx* ] [config=Debug]"),
           "A[sdk=macosx*][config=Debug]");
  CHECK_EQ(key("A[arch=]"), "A[arch=]");
  CHECK_EQ(key("A[arch]"), "invalid");
  CHECK_EQ(key("A[=x]"), "invalid");
  CHECK_EQ(key("A[arch=x"), "invalid");
  CHECK_EQ(key("A[arch=x]B"), "invalid");
  CHECK_EQ(key("[arch=x]"), "invalid");
  CHECK_EQ(key("A-B[arch=x]"), "invalid");
}

TEST("patterns") {
  CHECK(settings::matchPattern("macosx*", "macosx26.0"));
  CHECK(settings::matchPattern("macosx*", "macosx"));
  CHECK(!settings::matchPattern("macosx*", "iphoneos26.0"));
  CHECK(settings::matchPattern("*64", "x86_64"));
  CHECK(settings::matchPattern("x86*", "x86_64"));
  CHECK(settings::matchPattern("*", ""));
  CHECK(settings::matchPattern("a*b*c", "aXbYbZc"));
  CHECK(!settings::matchPattern("a*b*c", "aXbYbZ"));
  CHECK(settings::matchPattern("arm64", "arm64"));
  CHECK(!settings::matchPattern("arm64", "arm64e"));
  CHECK(!settings::matchPattern("", "a"));
}

TEST("conditions match all of their parameters") {
  settings::ConditionValues values;
  values.set("sdk", "macosx26.0");
  values.set("arch", "arm64");
  values.set("arch", "x86_64");
  REQUIRE(values.get("arch"));
  CHECK_EQ(*values.get("arch"), "x86_64");
  CHECK(!values.get("config"));

  settings::Assignment assignment;
  REQUIRE(settings::parseKey("A[sdk=macosx*][arch=x86_64]", assignment));
  CHECK(settings::matchConditions(assignment.conditions, values));
  REQUIRE(settings::parseKey("A[sdk=macosx*][arch=arm64]", assignment));
  CHECK(!settings::matchConditions(assignment.conditions, values));
  REQUIRE(settings::parseKey("A[config=*]", assignment));
  CHECK(!settings::matchConditions(assignment.conditions, values));
  REQUIRE(settings::parseKey("A", assignment));
  CHECK(settings::matchConditions(assignment.conditions, values));
}

TEST("conditions with a comma") {
  // Measured: F1[sdk=macosx*,arch=x86_64] is empty for x86_64 and for arm64.
  settings::ConditionValues values;
  values.set("sdk", "macosx26.0");
  values.set("arch", "x86_64");
  settings::Assignment assignment;
  REQUIRE(settings::parseKey("F1[sdk=macosx*,arch=x86_64]", assignment));
  REQUIRE(assignment.conditions.size() == 1u);
  CHECK_EQ(assignment.conditions[0].pattern, "macosx*,arch=x86_64");
  CHECK(!settings::matchConditions(assignment.conditions, values));
  REQUIRE(settings::parseKey("F2[sdk=macosx*,config=Debug]", assignment));
  values.set("config", "Debug");
  CHECK(!settings::matchConditions(assignment.conditions, values));
}
