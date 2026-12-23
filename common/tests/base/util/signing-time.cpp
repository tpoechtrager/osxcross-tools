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

#include "common/base/util/signing-time.h"

#include <cstdlib>
#include <cstdint>
#include <ctime>
#include <string>

#include "test-framework/test.h"

namespace {

void setEpoch(const char *value) {
  if (value)
    setenv("SOURCE_DATE_EPOCH", value, 1);
  else
    unsetenv("SOURCE_DATE_EPOCH");
}

} // unnamed namespace

#ifndef _WIN32
namespace {

int64_t getTime() {
  int64_t seconds = -1;
  std::string error;
  REQUIRE(util::getSigningTime(seconds, error));
  return seconds;
}

} // unnamed namespace

TEST("SOURCE_DATE_EPOCH sets the signing time") {
  setEpoch("1700000000");
  CHECK_EQ(getTime(), 1700000000);
  setEpoch("0");
  CHECK_EQ(getTime(), 0);
  setEpoch("253402300799");
  CHECK_EQ(getTime(), INT64_C(253402300799));
  setEpoch("-62167219200");
  CHECK_EQ(getTime(), INT64_C(-62167219200));

  const int64_t before = static_cast<int64_t>(time(nullptr));

  for (const char *value : {"", static_cast<const char *>(nullptr)}) {
    setEpoch(value);
    const int64_t now = getTime();
    CHECK(now >= before && now <= before + 5);
  }

  setEpoch(nullptr);
}

TEST("an invalid SOURCE_DATE_EPOCH") {
  const auto check = [](const char *value, const char *reason) {
    ut::Context context(value);
    setEpoch(value);
    int64_t seconds = 0;
    std::string error;
    CHECK(!util::getSigningTime(seconds, error));
    CHECK_EQ(error, "SOURCE_DATE_EPOCH " + std::string(reason) + ": \"" +
                        value + "\"");
  };

  for (const char *value : {"12x", "abc", " 5", "5 ", "+5", "-", "1.5"})
    check(value, "is not a number of seconds");

  for (const char *value : {"253402300800", "-62167219201",
                            "99999999999999999999"})
    check(value, "is outside the years 0 to 9999");

  setEpoch(nullptr);
}
#endif
