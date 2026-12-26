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

#include <cstddef>

#include "common/base/util/civil-time.h"

namespace http {

namespace {

const char *const Months = "JanFebMarAprMayJunJulAugSepOctNovDec";

} // unnamed namespace

bool parseDate(const std::string &text, int64_t &seconds) {
  // '0' stands for a digit and 'a' for a letter.
  const std::string pattern = "aaa, 00 aaa 0000 00:00:00 GMT";

  if (text.size() != pattern.size())
    return false;

  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const bool matches =
        pattern[i] == '0'   ? c >= '0' && c <= '9'
        : pattern[i] == 'a' ? (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                            : c == pattern[i];

    if (!matches)
      return false;
  }

  const auto number = [&text](size_t start, size_t size) {
    int value = 0;

    for (size_t i = start; i < start + size; ++i)
      value = value * 10 + (text[i] - '0');

    return value;
  };
  const size_t month = std::string(Months).find(text.substr(8, 3));

  if (month == std::string::npos || month % 3 != 0)
    return false;

  const util::CivilTime time = {number(12, 4),
                                static_cast<int>(month / 3) + 1,
                                number(5, 2),
                                number(17, 2),
                                number(20, 2),
                                number(23, 2)};

  if (time.hour > 23 || time.minute > 59 || time.second > 60)
    return false;

  const int64_t value = util::toSeconds(time);

  // No day 0, and no February 30.
  if (util::toCivilTime(value - time.second).day != time.day)
    return false;

  seconds = value;
  return true;
}

} // namespace http
