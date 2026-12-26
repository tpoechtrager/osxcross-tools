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

#include "common/codesign/distribution/report.h"

#include <set>

#include "test-framework/test.h"

TEST("the rules have different identifiers") {
  std::set<std::string> ids;
  distribution::Level last = distribution::LEVEL_ERROR;

  for (const distribution::Rule *rule : distribution::getRules()) {
    ut::Context context(rule->id);
    CHECK(ids.insert(rule->id).second);
    CHECK(rule->level >= last);
    CHECK(rule->level == distribution::LEVEL_NOT_CHECKED || *rule->advice);
    last = rule->level;
  }
}

TEST("equal findings of the architectures are one") {
  distribution::Report report;
  report.add(distribution::NoTimestamp, "a", "x86_64");
  report.add(distribution::OldSDK, "a", "x86_64", {"SDK 10.6"});
  report.add(distribution::NoTimestamp, "a", "arm64");
  report.add(distribution::OldSDK, "a", "arm64", {"SDK 10.8"});
  report.add(distribution::NoTimestamp, "b", "arm64");
  report.add(distribution::FileInMacOS, "c");
  REQUIRE(report.findings.size() == 5);
  CHECK_EQ(report.findings[0].architectures,
           std::vector<std::string>({"x86_64", "arm64"}));
  CHECK_EQ(report.findings[2].architectures,
           std::vector<std::string>({"arm64"}));
  CHECK_EQ(report.count(distribution::LEVEL_ERROR), 4u);
  CHECK_EQ(report.count(distribution::LEVEL_WARNING), 1u);
}
