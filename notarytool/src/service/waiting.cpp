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
#include <limits>

namespace service {

namespace {

constexpr int MaxFailures = 10;

bool isFinal(const std::string &status) {
  return status == "Accepted" || status == "Invalid" || status == "Rejected";
}

// Small programs take less than a minute. Apple allows 3500 requests per hour
// for a key, which several builds may share.
int getInterval(int64_t elapsed) {
  return elapsed < 60 ? 5 : elapsed < 10 * 60 ? 15 : 30;
}

} // unnamed namespace

WaitResult waitForSubmission(
    Client &client, Clock &clock, const std::string &id,
    int64_t timeoutSeconds,
    const std::function<void(const std::string &status)> &onStatus,
    Submission &submission, Failure &failure) {
  const int64_t start = clock.getSteadyTime();
  submission = Submission();
  submission.id = id;

  for (int failures = 0;;) {
    int64_t elapsed = clock.getSteadyTime() - start;
    int64_t remaining = timeoutSeconds ? timeoutSeconds - elapsed
                                       : std::numeric_limits<int>::max();
    Submission current;
    int64_t delay;

    if (client.pollSubmission(id, static_cast<int>(std::min<int64_t>(
                                      std::max<int64_t>(remaining, 5), 60)),
                              current, failure)) {
      if (current.status != submission.status)
        onStatus(current.status);

      submission = current;
      failures = 0;

      if (isFinal(submission.status))
        return WAIT_FINISHED;

      delay = getInterval(elapsed);
    } else {
      if (!failure.temporary || ++failures == MaxFailures)
        return WAIT_FAILED;

      delay = std::max(std::min(5 << (failures - 1), 60), failure.retryAfter);
    }

    // The request took time, too.
    elapsed = clock.getSteadyTime() - start;
    remaining = timeoutSeconds ? timeoutSeconds - elapsed : delay;

    if (remaining <= 0)
      return submission.status.empty() ? WAIT_FAILED : WAIT_TIMEOUT;

    clock.sleep(static_cast<int>(std::min(delay, remaining)));
  }
}

} // namespace service
