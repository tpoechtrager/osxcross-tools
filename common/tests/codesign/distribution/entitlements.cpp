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

#include "common/codesign/distribution/entitlements.h"

#include "test-framework/test.h"

TEST("the form of the XML entitlements") {
  const std::string start = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                            "<plist version=\"1.0\">";
  const std::string dict = "<dict><key>a</key><true/></dict>";
  const struct {
    std::string xml;
    const char *problem; // nullptr for a good one
  } cases[] = {
      {start + dict + "</plist>", nullptr},
      {start + "\n" + dict + "\n</plist>\r\n \n", nullptr},
      {start + "<dict/></plist>", nullptr},
      {start + "<!-- a comment -->" + dict + "</plist>", nullptr},
      {std::string("bplist00\xd0", 9), "a binary property list"},
      {"\xef\xbb\xbf" + start + dict + "</plist>",
       "a byte order mark at the start"},
      {start + "<dict><key>\xc3\xa9</key><true/></dict></plist>",
       "a character that is not ASCII at byte 71"},
      {"", "an incomplete XML property list"},
      {dict, "an incomplete XML property list"},
      {start + dict, "an incomplete XML property list"},
      {start + dict + "</plist>x",
       "characters after the end of the property list"},
      {start + dict + "</plist>" + std::string(1, '\0'),
       "characters after the end of the property list"},
      {start + "<dict><key>a</key></dict></plist>",
       "an XML property list that cannot be read"},
      {start + "<array/></plist>", "an XML property list that cannot be read"},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.xml);
    std::string problem;
    CHECK_EQ(distribution::checkEntitlementsFormat(util::toBytes(entry.xml),
                                                   problem),
             entry.problem == nullptr);
    CHECK_EQ(problem, entry.problem ? entry.problem : "");
  }
}

TEST("the ways to write true") {
  const struct {
    const char *value;
    bool set;
  } cases[] = {
      {"<true/>", true},
      {"<false/>", false},
      {"<integer>1</integer>", true},
      {"<integer>0</integer>", false},
      {"<string>true</string>", true},
      {"<string>YES</string>", true},
      {"<string>no</string>", false},
      {"<string></string>", false},
      {"<array><true/></array>", false},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.value);
    plist::Value value;
    REQUIRE(plist::parse("<plist><dict><key>a</key>" +
                             std::string(entry.value) + "</dict></plist>",
                         value));
    CHECK_EQ(distribution::isEntitlementSet(value, "a"), entry.set);
    CHECK(!distribution::isEntitlementSet(value, "b"));
  }
}
