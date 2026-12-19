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

#ifndef OSXCROSS_COMMON_BASE_HTTP_HTTP_H
#define OSXCROSS_COMMON_BASE_HTTP_HTTP_H

// A minimal HTTP/1.1 client for POST requests to time-stamp authorities.
// Plain HTTP only, as Apple's codesign accepts no other time-stamp URLs.

#include <string>

#include "common/base/util/bytes.h"

namespace http {

struct URL {
  std::string host; // without the brackets of an IPv6 address
  std::string port; // "80" if the URL has none
  std::string path; // "/" if the URL has none
  std::string hostHeader; // the host and port as the URL has them
};

// "http://host[:port][/path]", the scheme in any case; false for other
// schemes, a missing host and a port that is not a number.
bool parseURL(const std::string &text, URL &url);

struct Response {
  Response() : status(0) {}

  int status;
  std::string contentType;
  util::Bytes body;
};

enum PostResult { POST_OK, POST_FAILED, POST_TIMED_OUT };

// Sends 'body' and reads the response, with the connection closed after
// it. POST_FAILED: the host is unknown, the connection fails, or the
// response is not HTTP. POST_TIMED_OUT: the whole exchange took longer
// than 'timeoutSeconds'. Name resolution is not limited by the timeout.
PostResult post(const URL &url, const std::string &contentType,
                const util::Bytes &body, double timeoutSeconds,
                Response &response, std::string &error);

} // namespace http

#endif // OSXCROSS_COMMON_BASE_HTTP_HTTP_H
