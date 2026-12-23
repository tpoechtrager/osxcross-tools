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

#include "common/base/util/signing-time.h"

#include <cerrno>
#include <cstdlib>
#include <ctime>

#include "common/base/platform/platform.h"

namespace util {

bool getSigningTime(int64_t &seconds, std::string &error) {
  std::string epoch;

  if (!platform::getEnvironment("SOURCE_DATE_EPOCH", epoch) || epoch.empty()) {
    seconds = static_cast<int64_t>(time(nullptr));
    return true;
  }

  // strtoll() also takes white space and "+".
  const size_t digits = epoch[0] == '-' ? 1 : 0;

  if (epoch.size() == digits ||
      epoch.find_first_not_of("0123456789", digits) != std::string::npos) {
    error = "SOURCE_DATE_EPOCH is not a number of seconds: \"" + epoch + "\"";
    return false;
  }

  errno = 0;
  const long long value = strtoll(epoch.c_str(), nullptr, 10);

  // 0000-01-01 00:00:00 and 9999-12-31 23:59:59.
  if (errno || value < -62167219200LL || value > 253402300799LL) {
    error = "SOURCE_DATE_EPOCH is outside the years 0 to 9999: \"" + epoch +
            "\"";
    return false;
  }

  seconds = value;
  return true;
}

} // namespace util
