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

#ifndef OSXCROSS_COMMON_BASE_UTIL_SIGNING_TIME_H
#define OSXCROSS_COMMON_BASE_UTIL_SIGNING_TIME_H

#include <cstdint>
#include <string>

namespace util {

// The time to sign with, in seconds since 1970: SOURCE_DATE_EPOCH if it is
// set and not empty, otherwise now. This makes signatures reproducible when
// the time-stamp authority is not involved. Fails if SOURCE_DATE_EPOCH is not
// a decimal number or outside the years 0 to 9999, which a certificate time
// can hold.
bool getSigningTime(int64_t &seconds, std::string &error);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_SIGNING_TIME_H
