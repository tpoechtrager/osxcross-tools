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

#include "common/base/http/response.h"

#include <algorithm>

#include "common/base/util/bytes.h"
#include "test-framework/test.h"

namespace {

// Adds the text in parts of 'step' bytes and closes the connection. Returns
// "" or the error.
std::string parse(const std::string &text, size_t step,
                  http::Response &response, uint64_t maxBodySize = 1000) {
  http::ResponseParser parser(response, maxBodySize);
  std::string error;

  for (size_t i = 0; i < text.size(); i += step) {
    if (!parser.add(text.data() + i, std::min(step, text.size() - i), error))
      return error;
  }

  return parser.finish(error) ? std::string() : error;
}

// The status and the body, or the error; the same for parts of any size.
std::string read(const std::string &text, uint64_t maxBodySize = 1000) {
  std::string first;

  for (size_t step : {text.size() + 1, size_t(1), size_t(2), size_t(7)}) {
    http::Response response;
    const std::string error = parse(text, step, response, maxBodySize);
    const std::string result =
        error.empty() ? std::to_string(response.status) + " " +
                            util::toString(response.body)
                      : error;

    if (first.empty())
      first = result;

    CHECK_EQ(result, first);
  }

  return first;
}

const char *const InvalidChunks = "invalid chunks in the response";
const char *const NotHTTP = "the response is not HTTP";
const char *const TooEarly =
    "the connection was closed before the end of the response";

} // unnamed namespace

TEST("responses") {
  CHECK_EQ(read("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabc"),
           "200 abc");
  CHECK_EQ(read("HTTP/1.1 200\r\ncontent-length:0\r\n\r\n"), "200 ");
  CHECK_EQ(read("HTTP/1.0 404 \r\n\r\nuntil the end"), "404 until the end");
  CHECK_EQ(read("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabcdef"),
           "200 abc");
  CHECK_EQ(read("HTTP/1.1 204 None\r\n\r\nabc"), "204 ");
  CHECK_EQ(read("HTTP/1.1 304 Same\r\nContent-Length: 3\r\n\r\n"), "304 ");
  // Two times the same length is allowed (RFC 9110, 8.6).
  CHECK_EQ(read("HTTP/1.1 200 OK\r\nContent-Length: 1\r\n"
                "Content-Length: 1\r\n\r\na"),
           "200 a");
  // Interim responses.
  CHECK_EQ(read("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 103 Hints\r\n"
                "Link: a\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nb"),
           "200 b");

  http::Response response;
  CHECK_EQ(parse("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                 "X-Name: \t a b \t\r\nEmpty:\r\n\r\n",
                 1, response),
           "");
  CHECK_EQ(response.contentType, "text/plain");
  CHECK_EQ(response.getHeader("x-name"), "a b");
  CHECK_EQ(response.getHeader("X-NAME"), "a b");
  CHECK_EQ(response.getHeader("none"), "");
  CHECK_EQ(response.headers.size(), 3u);
}

TEST("chunked responses") {
  const std::string head =
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\n\r\n";
  CHECK_EQ(read(head + "3\r\nabc\r\nA;name=\"x\"\r\n0123456789\r\n0\r\n\r\n"),
           "200 abc0123456789");
  CHECK_EQ(read(head + "0001 ; a\r\nb\r\n000\r\nTrailer: x\r\n\r\nrest"),
           "200 b");
  // Some servers write a fixed number of digits.
  CHECK_EQ(read(head + "0000000000000003\r\nabc\r\n" +
                std::string(100, '0') + "\r\n\r\n"),
           "200 abc");
  CHECK_EQ(read(head + "3\r\nabc\r\n0\r\n"), TooEarly);
  CHECK_EQ(read(head + "3\r\nab"), TooEarly);

  for (const char *body :
       {"\r\n", "x\r\n", "-1\r\n", "0x3\r\nabc\r\n", "3 3\r\nabc\r\n",
        "3\r\nabcd\r\n", "10000000000000000\r\n", "fffffffffffffffff\r\n"}) {
    ut::Context context(body);
    CHECK_EQ(read(head + body), InvalidChunks);
  }

  CHECK_EQ(read(head + "ffffffffffffffff\r\n"), "the response is too large");
  CHECK_EQ(read(head + "3\nabc\r\n0\r\n\r\n"), "invalid line in the response");
  CHECK_EQ(read(head + std::string(2000, '0')), InvalidChunks);
}

TEST("responses that are not valid") {
  for (const char *text :
       {"HTTP/2 200 OK\r\n\r\n", "HTTP/1.1 20 OK\r\n\r\n",
        "HTTP/1.1 2000 OK\r\n\r\n", "HTTP/1.1 099 OK\r\n\r\n",
        "HTTP/1.1 600 OK\r\n\r\n", "HTTP/1.1  200 OK\r\n\r\n",
        "HTTP/1.1 200 OK\n\n", "SSH-2.0-x\r\n", "<html>", "\r\n"}) {
    ut::Context context(text);
    CHECK_EQ(read(text), NotHTTP);
  }

  const std::string status = "HTTP/1.1 200 OK\r\n";

  for (const char *header :
       {"no colon", ": x", "name : x", " folded: x", "a\tb: x"}) {
    ut::Context context(header);
    CHECK_EQ(read(status + header + "\r\n\r\n"),
             "invalid header in the response");
  }

  CHECK_EQ(read(status + "a: b\rc\r\n\r\n"), "invalid header in the response");
  CHECK_EQ(read(status + "a: b\n\r\n"), "invalid line in the response");

  for (const char *length : {"", "-1", "+1", "1,1", "0x1", "1 1", "1a",
                             "99999999999999999999"}) {
    ut::Context context(length);
    CHECK_EQ(read(status + "Content-Length: " + length + "\r\n\r\na"),
             "invalid Content-Length in the response");
  }

  CHECK_EQ(read(status + "Content-Length: 1\r\nContent-Length: 2\r\n\r\nab"),
           "invalid Content-Length in the response");

  const std::string encoding = "invalid Transfer-Encoding in the response";
  CHECK_EQ(read(status + "Content-Length: 1\r\nTransfer-Encoding: chunked"
                         "\r\n\r\n0\r\n\r\n"),
           encoding);
  CHECK_EQ(read(status + "Transfer-Encoding: gzip, chunked\r\n\r\n"),
           encoding);
  CHECK_EQ(read(status + "Transfer-Encoding: chunked\r\n"
                         "Transfer-Encoding: chunked\r\n\r\n"),
           encoding);
  CHECK_EQ(read("HTTP/1.1 101 Switch\r\n\r\n"),
           "the server switched to another protocol");
}

TEST("limits of responses") {
  const std::string status = "HTTP/1.1 200 OK\r\n";
  const std::string tooLarge = "the response is too large";
  const std::string body(11, 'a');
  CHECK_EQ(read(status + "Content-Length: 11\r\n\r\n" + body, 10), tooLarge);
  CHECK_EQ(read(status + "\r\n" + body, 10), tooLarge);
  CHECK_EQ(read(status + "Transfer-Encoding: chunked\r\n\r\n"
                         "a\r\n0123456789\r\n1\r\na\r\n",
                10),
           tooLarge);
  CHECK_EQ(read(status + "\r\n" + body, 11), "200 " + body);

  const std::string tooLong = "the header of the response is too long";
  CHECK_EQ(read(status + std::string(70000, 'a')), tooLong);
  std::string many = status;

  for (int i = 0; i < 10000; ++i)
    many += "a: b\r\n";

  CHECK_EQ(read(many + many), "invalid header in the response");
  CHECK_EQ(read(many + many.substr(status.size())), tooLong);
}

TEST("a sink for the body") {
  class Sink : public http::BodySink {
  public:
    bool write(const char *data, size_t size, std::string &error) override {
      text.append(data, size);
      error = "stopped";
      return text.size() <= 5;
    }

    std::string text;
  };

  Sink sink;
  http::Response response;
  http::ResponseParser parser(response, 100, &sink);
  std::string error;
  const std::string head = "HTTP/1.1 200 OK\r\n\r\nabcde";
  CHECK(parser.add(head.data(), head.size(), error));
  CHECK_EQ(sink.text, "abcde");
  CHECK(response.body.empty());
  CHECK(!parser.add("f", 1, error));
  CHECK_EQ(error, "stopped");
}

TEST("the response of a proxy to CONNECT") {
  http::Response response;
  std::string error;
  const std::string text = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n";
  http::ResponseParser parser(response, 100);
  parser.setTunnel();
  CHECK(parser.add(text.data(), text.size(), error));
  CHECK(parser.isComplete());

  http::ResponseParser other(response, 100);
  CHECK(other.add(text.data(), text.size(), error));
  CHECK(!other.isComplete());
}
