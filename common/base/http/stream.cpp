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

#include "common/base/http/stream.h"

namespace http {

namespace {

class PlainStream : public Stream {
public:
  explicit PlainStream(platform::Connection &connection)
      : connection(connection) {}

  Result read(char *buffer, size_t size, size_t &count,
              Clock::time_point deadline, std::string &error) override {
    return getResult(platform::receive(connection, buffer, size, count,
                                       getRemainingTime(deadline), error));
  }

  Result write(const char *data, size_t size, Clock::time_point deadline,
               std::string &error) override {
    return getResult(platform::sendAll(connection, std::string(data, size),
                                       getRemainingTime(deadline), error));
  }

  Result close(Clock::time_point, std::string &) override {
    return RESULT_OK;
  }

private:
  static Result getResult(platform::IoResult result) {
    switch (result) {
    case platform::IO_OK:
      return RESULT_OK;
    case platform::IO_TIMED_OUT:
      return RESULT_TIMED_OUT;
    case platform::IO_FAILED:
      break;
    }

    // An error of a socket that was connected: the other side or the network
    // ended the connection.
    return RESULT_CUT_OFF;
  }

  platform::Connection &connection;
};

} // unnamed namespace

std::unique_ptr<Stream> makePlainStream(platform::Connection &connection) {
  return std::unique_ptr<Stream>(new PlainStream(connection));
}

} // namespace http
