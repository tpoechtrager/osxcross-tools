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

#ifndef OSXCROSS_COMMON_BASE_HTTP_STREAM_H
#define OSXCROSS_COMMON_BASE_HTTP_STREAM_H

// What an HTTP connection goes through: the bare connection or TLS. The
// client (client.h) knows no TLS library: a program that needs https passes it
// the Connector of common/tls/tls.h.

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>

#include "common/base/platform/platform.h"

namespace http {

typedef std::chrono::steady_clock Clock;

enum Result {
  RESULT_OK,
  RESULT_FAILED,
  RESULT_TIMED_OUT, // the end time was reached
  RESULT_CUT_OFF,   // the connection ended without the end of the data
  RESULT_UNTRUSTED  // the certificate of the server is not valid for it
};

// The milliseconds until 'deadline', at least 0. Inline for the backends of
// TLS: the build tests them without this library.
inline int getRemainingTime(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
      deadline - Clock::now());
  const long long day = 24 * 60 * 60 * 1000;
  return static_cast<int>(
      left.count() <= 0 ? 0 : left.count() < day ? left.count() : day);
}

// Used by one thread at a time. On failure, 'error' is a text for the user;
// for RESULT_TIMED_OUT it is empty, because the caller knows what it waited
// for.
class Stream {
public:
  virtual ~Stream() {}

  // Waits for data and reads up to 'size' bytes. 'count' is 0 at the end of
  // the data. Without TLS, a connection that was cut off can look the same.
  virtual Result read(char *buffer, size_t size, size_t &count,
                      Clock::time_point deadline, std::string &error) = 0;

  // Writes all of the data.
  virtual Result write(const char *data, size_t size,
                       Clock::time_point deadline, std::string &error) = 0;

  // Tells the other side that no more data follows. The connection itself is
  // closed by its owner.
  virtual Result close(Clock::time_point deadline, std::string &error) = 0;
};

// The bare connection, which must outlive the stream.
std::unique_ptr<Stream> makePlainStream(platform::Connection &connection);

// Makes the streams for https.
class Connector {
public:
  virtual ~Connector() {}

  // Whether connect() can work; 'error' says why not. Asked before the
  // program connects to anything.
  virtual bool isAvailable(std::string &error) = 0;

  // Starts TLS over an open connection, which must outlive the stream. The
  // certificate of the server is always checked, also that it is for 'host'.
  virtual Result connect(platform::Connection &connection,
                         const std::string &host, Clock::time_point deadline,
                         std::unique_ptr<Stream> &stream,
                         std::string &error) = 0;
};

} // namespace http

#endif // OSXCROSS_COMMON_BASE_HTTP_STREAM_H
