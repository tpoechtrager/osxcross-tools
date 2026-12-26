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
