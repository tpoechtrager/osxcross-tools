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

#include "common/formats/image/volume-entry.h"

#include "test-framework/test.h"

TEST("times in nanoseconds are clamped to 64 bits") {
  using image::getNanosecondTime;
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
  CHECK_EQ(getNanosecondTime(-62167219200, 0), INT64_MIN);
}
