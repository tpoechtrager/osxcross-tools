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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_DEVELOPER_LOG_H
#define OSXCROSS_NOTARYTOOL_SERVICE_DEVELOPER_LOG_H

#include <string>

#include "common/base/json/json.h"
#include "service/client.h"
#include "service/clock.h"
#include "service/failure.h"
#include "service/log.h"

namespace service {

// Gets Apple's log of a submission. It has the reasons if the submission was
// not accepted. The log of another submission is a failure.
bool getDeveloperLog(Client &client, Clock &clock, const Log &log,
                     const std::string &id, json::Value &content,
                     Failure &failure);

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_DEVELOPER_LOG_H
