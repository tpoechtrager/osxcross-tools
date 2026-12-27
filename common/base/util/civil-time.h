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


#ifndef OSXCROSS_COMMON_BASE_UTIL_CIVIL_TIME_H
#define OSXCROSS_COMMON_BASE_UTIL_CIVIL_TIME_H

#include <cstdint>

namespace util {

// A time of day on a date of the proleptic Gregorian calendar, in UTC.
struct CivilTime {
  int64_t year;
  int month; // 1 to 12
  int day;   // 1 to 31
  int hour;
  int minute;
  int second;
};

// The date and time of 'seconds' since 1970-01-01 00:00:00 UTC; negative
// values are before 1970. Leap seconds do not exist here, as in POSIX time.
CivilTime toCivilTime(int64_t seconds);

// The seconds since 1970-01-01 00:00:00 UTC of a time. The month must be 1 to
// 12; a day, hour, minute or second beyond its range carries over.
int64_t toSeconds(const CivilTime &time);

// A time in nanoseconds since 1970, clamped to what 64 signed bits hold (the
// years 1677 to 2262). 'nanoseconds' is below 1000000000.
inline int64_t getNanosecondTime(int64_t seconds, uint32_t nanoseconds) {
  const int64_t perSecond = 1000000000;
  const int64_t latest = INT64_MAX / perSecond;
  const int64_t earliest = INT64_MIN / perSecond; // rounded towards zero

  if (seconds >= latest)
    return seconds > latest || nanoseconds > INT64_MAX % perSecond
               ? INT64_MAX
               : seconds * perSecond + nanoseconds;

  if (seconds >= earliest)
    return seconds * perSecond + nanoseconds;

  // The second before 'earliest' reaches INT64_MIN only with its end.
  const int64_t missing = perSecond - nanoseconds;
  return seconds < earliest - 1 || missing > -(INT64_MIN % perSecond)
             ? INT64_MIN
             : earliest * perSecond - missing;
}

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_CIVIL_TIME_H
