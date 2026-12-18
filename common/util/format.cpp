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

#include "common/util/format.h"

#include <cstdio>

namespace util {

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
  snprintf(text, sizeof(text), value >= 99.95 ? "%.0f %s"
                               : value >= 9.995 ? "%.1f %s" : "%.2f %s",
           value, Units[unit]);
  return text;
}

std::string formatBinaryBytes(uint64_t bytes) {
  char text[64];

  if (bytes >= (1u << 20)) {
    if (bytes % (1u << 20) == 0)
      snprintf(text, sizeof(text), "%llu MiB",
               static_cast<unsigned long long>(bytes >> 20));
    else
      snprintf(text, sizeof(text), "%.1f MiB", bytes / 1048576.0);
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

  if (seconds < 60) {
    snprintf(text, sizeof(text), "%.1f s", seconds);
    return text;
  }

  const unsigned long total = static_cast<unsigned long>(seconds + 0.5);
  snprintf(text, sizeof(text), "%lu min %lu s", total / 60, total % 60);
  return text;
}

std::string plural(uint64_t count, const char *one, const char *many) {
  return std::to_string(count) + " " + (count == 1 ? one : many);
}

} // namespace util
