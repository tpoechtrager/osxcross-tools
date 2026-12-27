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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_WAITING_H
#define OSXCROSS_NOTARYTOOL_SERVICE_WAITING_H

// Waiting until Apple has processed a submission.

#include <cstdint>
#include <functional>
#include <string>

#include "service/client.h"
#include "service/clock.h"
#include "service/failure.h"

namespace service {

enum WaitResult { WAIT_FINISHED, WAIT_TIMEOUT, WAIT_FAILED };

// Asks for the status until it is a final one: "Accepted", "Invalid" or
// "Rejected". Temporary failures do not end the waiting, unless there are many
// in a row. 'timeoutSeconds' is 0 for no limit; no request starts after it, and
// no request takes longer. 'onStatus' gets each new status. After WAIT_TIMEOUT,
// 'submission' has the last known status.
WaitResult waitForSubmission(
    Client &client, Clock &clock, const std::string &id,
    int64_t timeoutSeconds,
    const std::function<void(const std::string &status)> &onStatus,
    Submission &submission, Failure &failure);

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_WAITING_H
