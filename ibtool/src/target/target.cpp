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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "target/target.h"

#include <tuple>

namespace target {

bool Version::operator<(const Version &other) const {
  return std::tie(major, minor, patch) <
         std::tie(other.major, other.minor, other.patch);
}

bool parseVersion(const std::string &text, Version &version) {
  int parts[3] = {0, 0, 0};
  size_t count = 0;
  size_t digits = 0;
  for (const char c : text) {
    if (c >= '0' && c <= '9' && digits < 4) {
      parts[count] = parts[count] * 10 + (c - '0');
      ++digits;
    } else if (c == '.' && digits && count < 2) {
      ++count;
      digits = 0;
    } else {
      return false;
    }
  }
  if (!digits)
    return false;
  version = Version(parts[0], parts[1], parts[2]);
  return true;
}

std::vector<Version> getRuntimes(const Target &target) {
  std::vector<Version> runtimes(1, target.deployment);
  const std::vector<Version> changes =
      target.platform == MACOS
          ? std::vector<Version>{Version(10, 14), Version(11, 0)}
          : std::vector<Version>{Version(12, 3), Version(13, 0),
                                 Version(14, 0)};
  for (const Version &later : changes)
    if (target.deployment < later)
      runtimes.push_back(later);
  return runtimes;
}

} // namespace target
