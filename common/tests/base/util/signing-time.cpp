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
#include <ctime>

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
TEST("SOURCE_DATE_EPOCH sets the signing time") {
  setEpoch("1700000000");
  CHECK_EQ(util::getSigningTime(), 1700000000);
  setEpoch("0");
  CHECK_EQ(util::getSigningTime(), 0);

  const int64_t before = static_cast<int64_t>(time(nullptr));

  // Not a decimal number: the current time.
  for (const char *value : {"", "12x", "abc", " 5x"}) {
    setEpoch(value);
    const int64_t now = util::getSigningTime();
    CHECK(now >= before && now <= before + 5);
  }

  setEpoch(nullptr);
  const int64_t now = util::getSigningTime();
  CHECK(now >= before && now <= before + 5);
}
#endif
