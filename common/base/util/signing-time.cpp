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

#include <cstdlib>
#include <ctime>
#include <string>

#include "common/base/platform/platform.h"

namespace util {

int64_t getSigningTime() {
  std::string epoch;

  if (platform::getEnvironment("SOURCE_DATE_EPOCH", epoch)) {
    char *end = nullptr;
    const long long value = strtoll(epoch.c_str(), &end, 10);

    if (!epoch.empty() && !*end)
      return value;
  }

  return static_cast<int64_t>(time(nullptr));
}

} // namespace util
