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

#include "common/formats/package/requirements.h"

#include "test-framework/test.h"

namespace {

std::string dictionary(const std::string &content) {
  return "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>" + content +
         "</dict></plist>";
}

package::Requirements read(const std::string &content) {
  package::Requirements requirements;
  std::string error;
  REQUIRE(package::readRequirements(dictionary(content), requirements,
                                    error) == package::REQUIREMENTS_OK);
  return requirements;
}

std::string badValue(const std::string &content) {
  package::Requirements requirements;
  std::string error;
  CHECK(package::readRequirements(dictionary(content), requirements, error) ==
        package::REQUIREMENTS_BAD_VALUE);
  return error;
}

// "min" or "min<before" of each range, then "!value" of each ignored one.
std::string ranges(const std::vector<std::string> &os,
                   const std::string &package = std::string(),
                   const std::string &extra = std::string()) {
  package::Requirements requirements = read(extra);
  requirements.os = os;
  const package::OsRanges result =
      package::makeOsRanges(requirements, std::string(), package);
  std::string text;

  for (const package::OsRange &range : result.ranges)
    text += range.min + (range.before.empty() ? "" : "<" + range.before) + " ";

  for (const std::string &value : result.ignored)
    text += "!" + value + " ";

  return text;
}

const char *const Sysctl =
    "<key>sysctl-requirements</key><string>hw.ncpu &gt; 1</string>";
const char *const Metal =
    "<key>metal-device</key><string>isHeadless == 0</string>";

} // unnamed namespace

// The expected ranges are what productbuild of macOS 27 writes.
TEST("versions become ranges, the highest one open") {
  CHECK_EQ(ranges({"13.0", "12.3.1"}), "13.0 12.3.1<12.4 ");
  CHECK_EQ(ranges({"10.15.7", "10.14.6", "11.0"}),
           "11.0 10.14.6<10.15 10.15.7<10.16 ");
  CHECK_EQ(ranges({"26.0", "15.4", "27.1"}), "27.1 15.4<15.5 26.0<26.1 ");
  CHECK_EQ(ranges({"10.5", "10.6.8", "10.9"}),
           "10.9 10.5<10.6 10.6.8<10.7 ");
  CHECK_EQ(ranges({"12.0", "12.0"}), "12.0 ");
  CHECK_EQ(ranges({"12", "13", "14"}), "14 !12 !13 ");
  CHECK_EQ(ranges({"11.0", "13.2.1", "12"}), "13.2.1 11.0<11.1 !12 ");
  CHECK_EQ(ranges({"13", "12.0"}), "13 12.0<12.1 ");
  CHECK_EQ(ranges({"abc"}), "abc ");
  CHECK_EQ(ranges({}), "");
}

TEST("packages and graphics raise versions, sysctl drops old ones") {
  CHECK_EQ(ranges({"10.13"}, "12.0"), "12.0.0 ");
  CHECK_EQ(ranges({"10.13", "13.0"}, "12.0"), "13.0 12.0.0<12.1 ");
  CHECK_EQ(ranges({"12.0"}, "12.0"), "12.0 ");
  CHECK_EQ(ranges({}, "12.0"), "12.0.0 ");
  CHECK_EQ(ranges({"10.9"}, "", Metal), "10.14.4 ");
  CHECK_EQ(ranges({"11.0"}, "", Metal), "11.0 ");
  CHECK_EQ(ranges({"10.9", "10.12"}, "", Sysctl), "10.12 ");
  CHECK_EQ(ranges({"10.9", "10.10"}, "", Sysctl), "10.10 ");
  CHECK_EQ(ranges({"10.9", "10.9.9"}, "", Sysctl), "");

  const package::OsRanges floor =
      package::makeOsRanges(read(Metal), "", "");
  CHECK(floor.fromFloorsOnly);
  REQUIRE(floor.ranges.size() == 1);
  CHECK_EQ(floor.ranges[0].min, "10.14.4");
  CHECK(!package::makeOsRanges(read(Metal), "", "12.0").fromFloorsOnly);
  const package::OsRanges component =
      package::makeOsRanges(read(""), "11.5", "");
  REQUIRE(component.ranges.size() == 1);
  CHECK_EQ(component.ranges[0].min, "11.5");
}

TEST("the keys of a product definition are read") {
  const package::Requirements requirements = read(
      "<key>arch</key><array><string>arm64</string></array>"
      "<key>ram</key><real>0.5</real><key>home</key><true/>"
      "<key>bundle</key><array><dict><key>id</key><string>a.b</string>"
      "<key>path</key><string>/A.app</string><key>CFBundleVersion</key>"
      "<string>7</string></dict></array><key>all-bundles</key><false/>"
      "<key>gl-renderer</key><string>version &gt;= 2.0</string>"
      "<key>single-graphics-device</key><true/>");
  CHECK_EQ(requirements.architectures.at(0), "arm64");
  CHECK_EQ(requirements.ram, "0.50");
  CHECK(requirements.home);
  CHECK(!requirements.allBundles);
  REQUIRE(requirements.bundles.size() == 1);
  CHECK_EQ(requirements.bundles[0].id, "a.b");
  CHECK_EQ(requirements.bundles[0].version.text, "7");
  CHECK(!requirements.bundles[0].shortVersion.present);
  CHECK(!requirements.bundles[0].search);
  CHECK_EQ(requirements.glRenderer, "version >= 2");
  CHECK(requirements.singleGraphicsDevice);
}

TEST("wrong values of a product definition are named") {
  CHECK_EQ(badValue("<key>os</key><string>11.0</string>"),
           "unexpected value for key os");
  CHECK_EQ(badValue("<key>ram</key><string>8</string>"),
           "unexpected value for key ram");
  CHECK_EQ(badValue("<key>home</key><string>yes</string>"),
           "unexpected value for key home");
  CHECK_EQ(badValue("<key>bundle</key><array><dict><key>path</key>"
                    "<string>/A.app</string></dict></array>"),
           "incomplete required bundle specification for identifier "
           "\"(null)\" and path \"/A.app\"");
  CHECK_EQ(badValue("<key>sysctl-requirements</key><string>(((</string>"),
           "invalid predicate string for key sysctl-requirements");
  package::Requirements requirements;
  std::string error;
  CHECK(package::readRequirements("x", requirements, error) ==
        package::REQUIREMENTS_NOT_VALID);
}
