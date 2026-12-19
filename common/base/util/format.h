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

#ifndef OSXCROSS_COMMON_BASE_UTIL_FORMAT_H
#define OSXCROSS_COMMON_BASE_UTIL_FORMAT_H

// Numbers as short text for messages and progress lines. The output does not
// depend on the locale: the decimal separator is always '.'.

#include <cstdint>
#include <string>

namespace util {

// A size in units of 1000 with three significant digits: "0 bytes",
// "999 bytes", "1.00 kB", "74.6 MB", "812 kB", "2.07 GB", "12.3 TB". TB is
// the largest unit.
std::string formatBytes(uint64_t bytes);

// A size in units of 1024, for the sizes of buffers and blocks: "24 MiB",
// "1.5 MiB", "768 KiB" (rounded to the nearest KiB), "1000 bytes". Whole
// MiB have no decimal; there is no unit above MiB.
std::string formatBinaryBytes(uint64_t bytes);

// A duration: "0.4 s", "21.3 s" below a minute, then whole seconds as
// "3 min 5 s". The value is not negative.
std::string formatSeconds(double seconds);

// "<count> <one>" if the count is 1, else "<count> <many>": "1 chunk",
// "0 chunks", "3 chunks".
std::string plural(uint64_t count, const char *one, const char *many);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_FORMAT_H
