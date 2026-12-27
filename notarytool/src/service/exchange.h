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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_EXCHANGE_H
#define OSXCROSS_NOTARYTOOL_SERVICE_EXCHANGE_H

// What the requests to Apple's server and to the storage have in common.

#include <string>

#include "common/base/http/http.h"
#include "service/clock.h"
#include "service/failure.h"
#include "service/log.h"

namespace service {

// The time that is 'seconds' from now.
http::Clock::time_point getDeadline(double seconds);

// Sends a request over https and logs it as 'name', which must not have
// secrets. True if there is a response, whatever its status. Nothing is sent
// after the deadline.
bool exchange(const http::Request &request, const std::string &name,
              http::Clock::time_point deadline, const Log &log,
              http::Response &response, Failure &failure);

// Whether a later request may get a better status.
bool isTemporary(int status);

// The value of Retry-After in seconds, at most ten minutes; 0 without one.
int getRetryDelay(const http::Response &response);

// If the clock of this computer differs from that of the server, a sentence
// about it without the period, else empty. Both Apple's tokens and the
// signatures of S3 have a time.
std::string checkClock(const http::Response &response, Clock &clock);

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_EXCHANGE_H
