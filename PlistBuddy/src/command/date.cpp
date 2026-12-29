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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#include "command/date.h"

#include <stdio.h>
#include <time.h>

#include <cmath>
#include <sstream>

#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"

namespace command {

namespace {

// 1970-01-01 to 2001-01-01, the epoch of a plist date.
const int64_t AppleEpoch = 978307200;

const char *const Months[] = {"jan", "feb", "mar", "apr", "may", "jun",
                              "jul", "aug", "sep", "oct", "nov", "dec"};
const char *const Days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// Up to 'count' digits at 'pos'; false without one.
bool readNumber(const std::string &text, size_t &pos, size_t count,
                int &number) {
  const size_t start = pos;
  number = 0;

  while (pos < text.size() && pos - start < count && text[pos] >= '0' &&
         text[pos] <= '9')
    number = number * 10 + (text[pos++] - '0');

  return pos != start;
}

// Numbers separated by 'separator'.
bool readFields(const std::string &text, char separator, int (&field)[3]) {
  size_t pos = 0;

  for (size_t i = 0; i < 3; ++i) {
    if (i && (pos >= text.size() || text[pos++] != separator))
      return false;

    // Of the third number of a date, only two digits are read.
    if (!readNumber(text, pos, 2, field[i]))
      return false;
  }

  return true;
}

// The time of a local date in seconds since 1970.
bool toLocalSeconds(const util::CivilTime &date, int64_t &seconds) {
  struct tm parts = tm();
  parts.tm_year = static_cast<int>(date.year) - 1900;
  parts.tm_mon = date.month - 1;
  parts.tm_mday = date.day;
  parts.tm_hour = date.hour;
  parts.tm_min = date.minute;
  parts.tm_sec = date.second;
  parts.tm_isdst = -1;
  parts.tm_wday = -1; // stays on failure, -1 is also a valid time

  const time_t time = mktime(&parts);
  seconds = static_cast<int64_t>(time);
  return parts.tm_wday >= 0;
}

bool isWeekday(const std::string &text) {
  for (const char *day : Days) {
    if (util::asciiLower(text) == util::asciiLower(day))
      return true;
  }

  return false;
}

bool parseFields(const std::string &text, util::CivilTime &date, bool &utc) {
  std::istringstream stream(text);
  std::string word;

  if (!(stream >> word))
    return false;

  int field[3];

  if (word.find('/') != std::string::npos) {
    if (!readFields(word, '/', field))
      return false;

    date = {2000 + field[2], field[0], field[1], 0, 0, 0};
    utc = false;
    return true;
  }

  std::string month, day, time, year;

  if (!isWeekday(word) || !(stream >> month >> day >> time >> year))
    return false;

  date = {0, 0, 0, 0, 0, 0};

  for (int i = 0; i < 12; ++i) {
    if (util::asciiLower(month) == Months[i])
      date.month = i + 1;
  }

  size_t pos = 0;

  if (!date.month || !readNumber(day, pos, 2, date.day) || pos != day.size() ||
      !readFields(time, ':', field))
    return false;

  date.hour = field[0];
  date.minute = field[1];
  date.second = field[2];
  utc = year == "UTC" || year == "GMT";

  if (utc && !(stream >> year))
    return false;

  int number;
  pos = 0;

  // Four digits of the year; what follows is ignored.
  if (!readNumber(year, pos, 4, number))
    return false;

  date.year = number;
  return true;
}

} // unnamed namespace

bool parseDate(const std::string &text, plist::Value &date) {
  util::CivilTime civil;
  bool utc;

  if (!parseFields(text, civil, utc) || civil.month < 1 || civil.month > 12 ||
      civil.day < 1 || civil.day > 31)
    return false;

  int64_t seconds;

  // Where local time has no such date, it is taken as UTC.
  if (utc || !toLocalSeconds(civil, seconds))
    seconds = util::toSeconds(civil);

  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02dT%02d:%02d:%02dZ",
           static_cast<long long>(time.year), time.month, time.day, time.hour,
           time.minute, time.second);

  date = plist::Value();
  date.type = plist::Value::DATE;
  date.string = buffer;
  return true;
}

std::string formatDate(const plist::Value &date) {
  // The second the date is in, also before 2001.
  const int64_t seconds =
      static_cast<int64_t>(std::floor(plist::getDateSeconds(date))) +
      AppleEpoch;
  const time_t time = static_cast<time_t>(seconds);
  struct tm parts = tm();
#ifdef _WIN32
  // Fails for dates before 1970, which are shown in UTC then.
  const bool local = !localtime_s(&parts, &time);
#else
  const bool local = localtime_r(&time, &parts) != nullptr;
#endif
  char zone[64] = "UTC";
  util::CivilTime civil = util::toCivilTime(seconds);

  if (local) {
    civil = {parts.tm_year + 1900LL, parts.tm_mon + 1, parts.tm_mday,
             parts.tm_hour,          parts.tm_min,     parts.tm_sec};
    strftime(zone, sizeof(zone), "%Z", &parts);
  }

  // 1970-01-01 was a Thursday.
  const int64_t days = util::toSeconds(civil) / 86400 -
                       (util::toSeconds(civil) % 86400 < 0);
  const char *const weekday = Days[((days + 4) % 7 + 7) % 7];
  char month[4] = {static_cast<char>(Months[civil.month - 1][0] - 'a' + 'A'),
                   Months[civil.month - 1][1], Months[civil.month - 1][2], 0};
  char buffer[128];
  snprintf(buffer, sizeof(buffer), "%s %s %02d %02d:%02d:%02d %s %lld",
           weekday, month, civil.day, civil.hour, civil.minute, civil.second,
           zone, static_cast<long long>(civil.year));
  return buffer;
}

} // namespace command
