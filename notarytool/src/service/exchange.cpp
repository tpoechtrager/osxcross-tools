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

#include "service/exchange.h"

#include <algorithm>
#include <cstdlib>

#include "common/base/http/date.h"
#include "common/base/util/build-info.h"
#include "common/base/util/format.h"
#include "common/tls/tls.h"

namespace service {

namespace {

constexpr int MaxRetryDelay = 10 * 60;
constexpr int64_t MaxClockDifference = 2 * 60;

} // unnamed namespace

http::Clock::time_point getDeadline(double seconds) {
  return http::Clock::now() + std::chrono::duration_cast<http::Clock::duration>(
                                  std::chrono::duration<double>(seconds));
}

bool exchange(const http::Request &request, const std::string &name,
              http::Clock::time_point deadline, const Log &log,
              http::Response &response, Failure &failure) {
  failure = Failure();
  response = http::Response();

  // The addresses are made here or checked before. This is the last guard for
  // the secrets in the headers.
  if (!request.url.secure) {
    failure.text = "a request without https is not allowed";
    return false;
  }

  // Added here, after the signature of S3, which does not cover it.
  http::Request sent = request;
  sent.headers.push_back(
      {"User-Agent", "notarytool/" + util::getShortCommit()});

  const http::Clock::time_point start = http::Clock::now();

  if (start >= deadline) {
    failure.text = request.url.host + ": timed out";
    failure.temporary = true;
    return false;
  }

  const http::Result result = http::send(sent, &tls::getConnector(), deadline,
                                         response, failure.text);
  const double seconds =
      std::chrono::duration<double>(http::Clock::now() - start).count();

  if (result != http::RESULT_OK) {
    failure.text = log.clean(failure.text);
    failure.temporary = result != http::RESULT_UNTRUSTED;

    // It names the host only for failed connections.
    if (failure.text.find(request.url.host) == std::string::npos)
      failure.text = request.url.host + ": " + failure.text;

    log.write(name + ": " + failure.text);
    return false;
  }

  log.write(name + ": status " + std::to_string(response.status) + " after " +
            util::formatSeconds(seconds));
  return true;
}

bool isTemporary(int status) {
  return status == 408 || status == 429 || status / 100 == 5;
}

int getRetryDelay(const http::Response &response) {
  const std::string value = response.getHeader("Retry-After");

  if (value.empty() || value.size() > 9 ||
      value.find_first_not_of("0123456789") != std::string::npos)
    return 0;

  return std::min(atoi(value.c_str()), MaxRetryDelay);
}

std::string checkClock(const http::Response &response, Clock &clock) {
  int64_t serverTime = 0;

  if (!http::parseDate(response.getHeader("Date"), serverTime))
    return std::string();

  const int64_t difference = clock.getTime() - serverTime;

  if (std::llabs(difference) <= MaxClockDifference)
    return std::string();

  return "The clock of this computer is " +
         util::formatSeconds(static_cast<double>(std::llabs(difference))) +
         (difference < 0 ? " behind" : " ahead of") +
         " that of the server; the login needs the right time";
}

} // namespace service
