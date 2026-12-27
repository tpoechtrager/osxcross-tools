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

#include "service/waiting.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace service {

namespace {

constexpr int MaxFailures = 10;
constexpr double MaxRequestTime = 60;
// What the last request before the end of the time gets.
constexpr double LastRequestTime = 5;

bool isFinal(const std::string &status) {
  return status == "Accepted" || status == "Invalid" || status == "Rejected";
}

// Small programs take less than a minute. Apple allows 3500 requests per hour
// for a key, which several builds may share.
int getInterval(double elapsed) {
  return elapsed < 60 ? 5 : elapsed < 10 * 60 ? 15 : 30;
}

} // unnamed namespace

WaitResult waitForSubmission(
    Client &client, Clock &clock, const std::string &id,
    int64_t timeoutSeconds,
    const std::function<void(const std::string &status)> &onStatus,
    Submission &submission, Failure &failure) {
  const double start = clock.getSteadyTime();
  const double end = timeoutSeconds
                         ? start + static_cast<double>(timeoutSeconds)
                         : std::numeric_limits<double>::infinity();
  submission = Submission();
  submission.id = id;

  for (int failures = 0;;) {
    const double requestTime = clock.getSteadyTime();

    if (requestTime >= end)
      return submission.status.empty() ? WAIT_FAILED : WAIT_TIMEOUT;

    Submission current;
    int delay;
    int minDelay = 0;

    if (client.pollSubmission(id, std::min(end - requestTime, MaxRequestTime),
                              current, failure)) {
      if (current.status != submission.status)
        onStatus(current.status);

      submission = current;
      failures = 0;

      if (isFinal(submission.status))
        return WAIT_FINISHED;

      delay = getInterval(requestTime - start);
    } else {
      if (!failure.temporary || ++failures == MaxFailures)
        return WAIT_FAILED;

      minDelay = failure.retryAfter;
      delay = std::max(std::min(5 << (failures - 1), 60), minDelay);
    }

    // The request took time, too.
    const double remaining = std::max(end - clock.getSteadyTime(), 0.0);
    const double untilLast = remaining - LastRequestTime;
    double pause = std::min<double>(delay, remaining);

    if (pause > untilLast && untilLast > 0 && minDelay <= untilLast)
      pause = untilLast;

    clock.sleep(static_cast<int>(std::ceil(pause)));
  }
}

} // namespace service
