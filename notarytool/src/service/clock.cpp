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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "service/clock.h"

#include <ctime>

#include "common/base/platform/platform.h"

namespace service {

int64_t Clock::getTime() { return static_cast<int64_t>(time(nullptr)); }

void Clock::sleep(int seconds) {
  platform::sleepMilliseconds(static_cast<unsigned>(seconds) * 1000);
}

} // namespace service
