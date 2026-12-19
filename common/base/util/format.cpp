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

#include "common/base/util/format.h"

#include <clocale>
#include <cstdio>

namespace util {

namespace {

// 'value' with 'decimals' digits after the separator. snprintf() rounds like
// before, but writes the separator of the current locale, which is replaced
// by '.'.
std::string fixed(double value, int decimals) {
  char text[64];
  snprintf(text, sizeof(text), "%.*f", decimals, value);
  std::string result = text;
  const lconv *conv = localeconv();
  const std::string separator =
      conv && conv->decimal_point ? conv->decimal_point : ".";
  const size_t at = result.find(separator);

  if (at != std::string::npos && separator != ".")
    result.replace(at, separator.size(), ".");

  return result;
}

} // unnamed namespace

std::string formatBytes(uint64_t bytes) {
  static const char *const Units[] = {"bytes", "kB", "MB", "GB", "TB"};
  char text[64];

  if (bytes < 1000) {
    snprintf(text, sizeof(text), "%llu bytes",
             static_cast<unsigned long long>(bytes));
    return text;
  }

  double value = static_cast<double>(bytes);
  int unit = 0;

  while (value >= 999.5 && unit < 4) {
    value /= 1000;
    unit++;
  }

  // Three digits: 2.07, 74.6, 812.
  return fixed(value, value >= 99.95 ? 0 : value >= 9.995 ? 1 : 2) + " " +
         Units[unit];
}

std::string formatBinaryBytes(uint64_t bytes) {
  char text[64];

  if (bytes >= (1u << 20)) {
    if (bytes % (1u << 20) == 0)
      snprintf(text, sizeof(text), "%llu MiB",
               static_cast<unsigned long long>(bytes >> 20));
    else
      return fixed(bytes / 1048576.0, 1) + " MiB";
  } else if (bytes >= 1024) {
    snprintf(text, sizeof(text), "%llu KiB",
             static_cast<unsigned long long>((bytes + 512) >> 10));
  } else {
    snprintf(text, sizeof(text), "%llu bytes",
             static_cast<unsigned long long>(bytes));
  }

  return text;
}

std::string formatSeconds(double seconds) {
  char text[64];

  if (seconds < 60)
    return fixed(seconds, 1) + " s";

  const unsigned long total = static_cast<unsigned long>(seconds + 0.5);
  snprintf(text, sizeof(text), "%lu min %lu s", total / 60, total % 60);
  return text;
}

std::string plural(uint64_t count, const char *one, const char *many) {
  return std::to_string(count) + " " + (count == 1 ? one : many);
}

} // namespace util
