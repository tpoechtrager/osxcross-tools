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

#include "common/codesign/signature/info-plist.h"

#include <string>

#include "test-framework/test.h"

TEST("the first Info.plist of a section counts, and not what follows it") {
  const std::string first =
      "<plist version=\"1.0\"><dict><key>a</key><string>1</string></dict>"
      "</plist>";
  const std::string second =
      "<plist version=\"1.0\"><dict><key>a</key><string>2</string></dict>"
      "</plist>";

  for (const std::string &rest : {std::string(), second,
                                  std::string("junk\n"),
                                  std::string(4, '\0')}) {
    plist::Value value;
    REQUIRE(signature::parseInfoPlistSection(util::toBytes(first + rest),
                                             value));
    CHECK_EQ(value["a"].string, "1");
  }

  plist::Value value;
  CHECK(!signature::parseInfoPlistSection(util::toBytes("junk"), value));
  CHECK(!signature::parseInfoPlistSection(util::toBytes("junk</plist>"),
                                          value));
}
