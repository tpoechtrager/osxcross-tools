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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_CLOCK_H
#define OSXCROSS_NOTARYTOOL_SERVICE_CLOCK_H

#include <cstdint>

namespace service {

// The time and the waiting, which the tests replace.
class Clock {
public:
  virtual ~Clock() {}

  // Seconds since 1970.
  virtual int64_t getTime();
  // Seconds of a clock that nobody can set.
  virtual int64_t getSteadyTime();
  virtual void sleep(int seconds);
};

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_CLOCK_H
