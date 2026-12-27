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

#include "service/developer-log.h"

#include "common/base/http/http.h"
#include "common/base/util/text.h"
#include "service/exchange.h"

namespace service {

namespace {

constexpr int Attempts = 3;
constexpr int TimeoutSeconds = 10 * 60;
constexpr int StallSeconds = 60;
constexpr uint64_t MaxSize = 64 << 20;
// About 200 MB of memory. The log has less than ten values for each file and
// each issue.
constexpr size_t MaxValues = 2000000;

// The address is signed. No login is sent to it.
bool download(const http::URL &address, const std::string &id, const Log &log,
              json::Value &content, Failure &failure) {
  http::Request request;
  request.url = address;
  request.maxResponseSize = MaxSize;
  request.stallSeconds = StallSeconds;
  http::Response response;

  if (!exchange(request, "GET of the log from " + address.host,
                getDeadline(TimeoutSeconds), log, response, failure))
    return false;

  if (response.status != 200) {
    failure.text = address.host + ": cannot get the log (status " +
                   std::to_string(response.status) + ")";
    // The address may have expired.
    failure.temporary = isTemporary(response.status) || response.status == 403;
    failure.retryAfter = getRetryDelay(response);
    return false;
  }

  const std::string text = util::toString(response.body);

  if (!util::isUTF8(text) || !json::parse(text, content, MaxValues)) {
    failure.text = address.host + ": the log is not JSON or has more than " +
                   std::to_string(MaxValues) + " values";
    return false;
  }

  if (util::asciiLower(content["jobId"].string) != util::asciiLower(id)) {
    failure.text = address.host + ": the log is not that of the submission";
    return false;
  }

  return true;
}

} // unnamed namespace

bool getDeveloperLog(Client &client, Clock &clock, const Log &log,
                     const std::string &id, json::Value &content,
                     Failure &failure) {
  for (int attempt = 1;; ++attempt) {
    http::URL address;

    if (!client.getLogAddress(id, address, failure))
      return false;

    if (download(address, id, log, content, failure))
      return true;

    if (!failure.temporary || attempt == Attempts)
      return false;

    clock.sleep(2 * attempt);
  }
}

} // namespace service
