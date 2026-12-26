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

#include "common/tls/tls.h"

namespace tls {

void Transport::start(http::Clock::time_point newDeadline) {
  deadline = newDeadline;
}

bool Transport::send(const char *data, size_t size) {
  if (result == http::RESULT_OK)
    result = sendData(data, size, deadline, failure);

  return result == http::RESULT_OK;
}

bool Transport::receive(char *buffer, size_t size, size_t &count) {
  count = 0;

  if (result == http::RESULT_OK && !ended) {
    result = receiveData(buffer, size, count, deadline, failure);
    ended = result == http::RESULT_OK && count == 0;
  }

  return result == http::RESULT_OK;
}

http::Result Transport::explain(const std::string &libraryError,
                                std::string &error) const {
  if (result == http::RESULT_TIMED_OUT) {
    error.clear();
    return result;
  }

  if (result != http::RESULT_OK || ended) {
    error = "the connection was cut off";

    if (!failure.empty())
      error += ": " + failure;

    return http::RESULT_CUT_OFF;
  }

  error = libraryError;
  return http::RESULT_FAILED;
}

} // namespace tls
