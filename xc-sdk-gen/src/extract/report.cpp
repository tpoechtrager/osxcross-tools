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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/report.h"

#include <algorithm>
#include <cstdio>
#include <ostream>

namespace extract {

Reporter::Reporter(std::ostream &stream, Verbosity level, bool progressLine)
    : stream(stream), verbosity(level), progressLine(progressLine), shown(0) {}

void Reporter::line(Verbosity wanted, const std::string &text) {
  if (!shows(wanted))
    return;

  endProgress();
  stream << text << "\n" << std::flush;
}

void Reporter::progress(const std::string &text) {
  if (!progressLine || verbosity == QUIET)
    return;

  stream << "\r" << text;

  // A shorter line leaves the end of the longer one on the screen.
  if (text.size() < shown)
    stream << std::string(shown - text.size(), ' ') << "\r" << text;

  stream << std::flush;
  shown = text.size();
}

void Reporter::endProgress() {
  if (shown == 0)
    return;

  stream << "\r" << std::string(shown, ' ') << "\r" << std::flush;
  shown = 0;
}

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

std::string baseName(const std::string &path) {
  const size_t at = path.find_last_of("/\\");
  return at == std::string::npos ? path : path.substr(at + 1);
}

} // namespace extract
