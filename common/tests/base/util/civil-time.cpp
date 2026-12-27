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


#include "common/base/util/civil-time.h"

#include "test-framework/test.h"

namespace {

void checkTime(int64_t seconds, int64_t year, int month, int day, int hour,
               int minute, int second) {
  const util::CivilTime time = util::toCivilTime(seconds);
  CHECK_EQ(time.year, year);
  CHECK_EQ(time.month, month);
  CHECK_EQ(time.day, day);
  CHECK_EQ(time.hour, hour);
  CHECK_EQ(time.minute, minute);
  CHECK_EQ(time.second, second);
  CHECK_EQ(util::toSeconds(time), seconds);
}

} // unnamed namespace

// The expected values are those of Python's datetime.
TEST("toCivilTime() gives the date and time in UTC, toSeconds() the reverse") {
  checkTime(0, 1970, 1, 1, 0, 0, 0);
  checkTime(-1, 1969, 12, 31, 23, 59, 59);
  checkTime(951782400, 2000, 2, 29, 0, 0, 0);
  checkTime(1700000000, 2023, 11, 14, 22, 13, 20);
  checkTime(4107542400, 2100, 3, 1, 0, 0, 0);
  checkTime(253402300799, 9999, 12, 31, 23, 59, 59);
  checkTime(-62135596800, 1, 1, 1, 0, 0, 0);
}

TEST("toSeconds() carries values beyond their range over") {
  CHECK_EQ(util::toSeconds({2023, 2, 31, 0, 0, 0}),
           util::toSeconds({2023, 3, 3, 0, 0, 0}));
  CHECK_EQ(util::toSeconds({2016, 12, 31, 23, 59, 60}), 1483228800);
}

TEST("times in nanoseconds are clamped to 64 bits") {
  using util::getNanosecondTime;
  CHECK_EQ(getNanosecondTime(0, 0), 0);
  CHECK_EQ(getNanosecondTime(1000000000, 123456789), 1000000000123456789);
  CHECK_EQ(getNanosecondTime(-1, 750000000), -250000000);
  // INT64_MAX is 9223372036854775807.
  CHECK_EQ(getNanosecondTime(9223372036, 854775806), INT64_MAX - 1);
  CHECK_EQ(getNanosecondTime(9223372036, 854775808), INT64_MAX);
  CHECK_EQ(getNanosecondTime(9223372037, 0), INT64_MAX);
  // 9999-12-31 23:59:59, the largest SOURCE_DATE_EPOCH.
  CHECK_EQ(getNanosecondTime(253402300799, 0), INT64_MAX);
  CHECK_EQ(getNanosecondTime(-9223372036, 0), -9223372036000000000);
  CHECK_EQ(getNanosecondTime(-9223372037, 0), INT64_MIN);
  // INT64_MIN is -9223372036854775808, which only the end of this second
  // reaches.
  CHECK_EQ(getNanosecondTime(-9223372037, 500000000), -9223372036500000000);
  CHECK_EQ(getNanosecondTime(-9223372037, 145224193), INT64_MIN + 1);
  CHECK_EQ(getNanosecondTime(-9223372037, 145224192), INT64_MIN);
  CHECK_EQ(getNanosecondTime(-9223372037, 145224191), INT64_MIN);
  CHECK_EQ(getNanosecondTime(-9223372038, 999999999), INT64_MIN);
  CHECK_EQ(getNanosecondTime(-62167219200, 0), INT64_MIN);
}
