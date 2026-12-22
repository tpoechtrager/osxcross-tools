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

namespace util {

// The time to sign with, in seconds since 1970: SOURCE_DATE_EPOCH if it is
// set to a decimal number, otherwise now. This makes signatures
// reproducible when the time-stamp authority is not involved.
int64_t getSigningTime();

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_SIGNING_TIME_H
