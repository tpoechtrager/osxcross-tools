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

// An HTTP/1.1 client. Each request has a connection of its own. Redirects are
// not followed: the caller gets the response with the status 3xx. So the
// headers of a request, which may hold a secret, reach no other server.

#include <memory>
#include <string>
#include <vector>

#include "common/base/http/response.h"
#include "common/base/http/stream.h"
#include "common/base/util/bytes.h"

namespace http {

struct URL {
  URL() : secure(false) {}

  bool secure;      // https
  std::string host; // without the brackets of an IPv6 address
  std::string port; // without leading zeros; "80", or "443" for https, if
                    // the URL has none
  std::string path; // "/" if the URL has none
  std::string hostHeader; // the host and port as the URL has them
};

// "http[s]://host[:port][/path]", the scheme in any case; false for other
// schemes, a missing host and a port that is not a number.
bool parseURL(const std::string &text, URL &url);

// A proxy that is reached with plain HTTP. Requests with https go through it
// with CONNECT, so it does not see their contents. Requests with http are sent
// to it whole.
struct Proxy {
  std::string host; // empty: no proxy
  std::string port;
  std::string authorization; // the value of Proxy-Authorization, or empty
};

// The proxy for 'url', unless no_proxy or NO_PROXY lists the host: from
// https_proxy or HTTPS_PROXY for https, from http_proxy for http. HTTP_PROXY is
// ignored, as curl does, because CGI servers set it from a request header.
// False if the variable has something other than
// "[http://][user:password@]host[:port]".
bool findProxy(const URL &url, Proxy &proxy, std::string &error);

// The body of a request while it is sent.
class BodySource {
public:
  virtual ~BodySource() {}

  // Reads up to 'size' bytes; 'count' is 0 only at the end.
  virtual bool read(char *buffer, size_t size, size_t &count,
                    std::string &error) = 0;
};

struct Request {
  Request()
      : method("GET"), source(nullptr), sourceSize(0), sink(nullptr),
        maxResponseSize(1 << 20), stallSeconds(0) {}

  std::string method; // "GET", "POST" or "PUT"
  URL url;
  // Without Host, Content-Length, Transfer-Encoding and Connection, which the
  // client sets.
  std::vector<Header> headers;

  // The body: 'body', or 'sourceSize' bytes of 'source' if it is set.
  util::Bytes body;
  BodySource *source;
  uint64_t sourceSize;

  BodySink *sink; // gets the body of the response, whatever its status
  uint64_t maxResponseSize;

  // The longest time without progress, for long transfers with a distant
  // deadline; 0: only the deadline counts. The connection, the tunnel through a
  // proxy and the TLS handshake have to be complete within this time each.
  int stallSeconds;
};

// Sends the request and reads the response. 'deadline' is the end time of the
// whole exchange, without the name resolution. 'connector' makes the TLS of
// https and may be null without it; then https is an error. RESULT_OK means a
// complete response, with any status. If the request could not be sent as a
// whole, only a response that is no success (2xx) counts. 'error' names the
// host if the connection failed. After a failure, response.wasSent tells
// whether the server may have acted on the request.
Result send(const Request &request, Connector *connector,
            Clock::time_point deadline, Response &response,
            std::string &error);

// send() with POST for a short exchange.
Result post(const URL &url, const std::string &contentType,
            const util::Bytes &body, double timeoutSeconds,
            Response &response, std::string &error,
            Connector *connector = nullptr);

} // namespace http

#endif // OSXCROSS_COMMON_BASE_HTTP_HTTP_H
