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

#include "common/base/http/date.h"

#include "test-framework/test.h"

TEST("dates of HTTP headers") {
  int64_t seconds = 0;
  // The example of RFC 9110; the values are those of Python's datetime.
  CHECK(http::parseDate("Sun, 06 Nov 1994 08:49:37 GMT", seconds));
  CHECK_EQ(seconds, 784111777);
  CHECK(http::parseDate("Thu, 29 Feb 2024 00:00:00 GMT", seconds));
  CHECK_EQ(seconds, 1709164800);

  for (const char *text :
       {"", "Sunday, 06-Nov-94 08:49:37 GMT", "Sun Nov  6 08:49:37 1994",
        "Sun, 06 Nov 1994 08:49:37 UTC", "Sun, 06 Nov 1994 08:49:37 GMT ",
        "Sun, 6 Nov 1994 08:49:37 GMT", "Sun, 06 anF 1994 08:49:37 GMT",
        "Sun, 06 nov 1994 08:49:37 GMT", "Sun, 00 Nov 1994 08:49:37 GMT",
        "Sun, 31 Nov 1994 08:49:37 GMT", "Sun, 06 Nov 1994 24:00:00 GMT",
        "Sun, 06 Nov 1994 08:60:37 GMT", "Sun, -6 Nov 1994 08:49:37 GMT"}) {
    ut::Context context(text);
    CHECK(!http::parseDate(text, seconds));
  }

  CHECK_EQ(seconds, 1709164800);
}
