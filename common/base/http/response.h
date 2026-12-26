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

#ifndef OSXCROSS_COMMON_BASE_HTTP_RESPONSE_H
#define OSXCROSS_COMMON_BASE_HTTP_RESPONSE_H

// A strict parser for the response to one HTTP/1.1 request (RFC 9112). What
// two readers could understand in different ways is an error: a length next
// to chunks, two different lengths, folded header lines, lines that end
// without a CR.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace http {

struct Header {
  std::string name;
  std::string value;
};

struct Response {
  Response() : status(0), wasSent(false) {}

  // The value of the first header with the name (any case), or "".
  std::string getHeader(const std::string &name) const;

  int status;
  bool wasSent; // http::send() began to send the request
  std::string contentType;
  std::vector<Header> headers; // the names in lower case
  util::Bytes body;            // empty if the request had a BodySink
};

// Gets the body of a response while it arrives.
class BodySink {
public:
  virtual ~BodySink() {}
  virtual bool write(const char *data, size_t size, std::string &error) = 0;
};

class ResponseParser {
public:
  // Appends the body to response.body, or writes it to 'sink'. A longer body
  // than 'maxBodySize' is an error.
  ResponseParser(Response &response, uint64_t maxBodySize,
                 BodySink *sink = nullptr);

  // Of a request with CONNECT: a response with status 2xx has no body, whatever
  // its headers say.
  void setTunnel() { tunnel = true; }

  // Takes the next part of the response, of any size. Data after the end of the
  // response is ignored.
  bool add(const char *data, size_t size, std::string &error);

  // The other side has closed the connection. That ends a body without a
  // length; otherwise a response that is not complete is an error.
  bool finish(std::string &error);

  bool isComplete() const { return state == COMPLETE; }

private:
  enum State {
    STATUS_LINE,
    HEADERS,
    BODY,       // 'left' bytes follow
    UNTIL_CLOSE,
    CHUNK_SIZE,
    CHUNK,      // 'left' bytes follow
    CHUNK_END,
    TRAILERS,
    COMPLETE
  };

  bool addLine(std::string &error);
  bool addBody(const char *data, size_t size, std::string &error);
  bool parseStatusLine();
  bool parseHeader(std::string &error);
  bool startBody(std::string &error);
  bool parseChunkSize(std::string &error);

  Response &response;
  const uint64_t maxBodySize;
  BodySink *const sink;
  bool tunnel;
  State state;
  std::string line;
  size_t headSize; // of the lines so far that are not chunk sizes
  uint64_t left;
  uint64_t bodySize;
};

} // namespace http

#endif // OSXCROSS_COMMON_BASE_HTTP_RESPONSE_H
