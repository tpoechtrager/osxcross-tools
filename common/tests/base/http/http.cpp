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

#include "common/base/http/http.h"

#include <chrono>
#include <cstring>

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/tests/harness/timestamps.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A port on 127.0.0.1 that nothing listens on.
std::string getClosedPort() {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(fd >= 0);
  sockaddr_in address;
  memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t size = sizeof(address);
  REQUIRE(bind(fd, reinterpret_cast<sockaddr *>(&address), size) == 0);
  REQUIRE(getsockname(fd, reinterpret_cast<sockaddr *>(&address), &size) ==
          0);
  close(fd);
  return std::to_string(ntohs(address.sin_port));
}

http::URL parse(const std::string &text) {
  http::URL url;
  REQUIRE(http::parseURL(text, url));
  return url;
}

} // unnamed namespace

TEST("URLs") {
  http::URL url = parse("http://timestamp.apple.com/ts01");
  CHECK_EQ(url.host, "timestamp.apple.com");
  CHECK_EQ(url.port, "80");
  CHECK_EQ(url.path, "/ts01");
  CHECK_EQ(url.hostHeader, "timestamp.apple.com");

  url = parse("HTTP://127.0.0.1:8080");
  CHECK_EQ(url.host, "127.0.0.1");
  CHECK_EQ(url.port, "8080");
  CHECK_EQ(url.path, "/");
  CHECK_EQ(url.hostHeader, "127.0.0.1:8080");

  url = parse("http://[::1]:81/a/b?c=d#e");
  CHECK_EQ(url.host, "::1");
  CHECK_EQ(url.port, "81");
  CHECK_EQ(url.path, "/a/b?c=d");
  CHECK_EQ(url.hostHeader, "[::1]:81");

  for (const char *text :
       {"", "none", "https://timestamp.apple.com/ts01", "http://",
        "http:///ts", "http://host:x/ts",
        "http://host:0/ts", "http://host:65536/ts", "http://[::1/ts",
        "http://user@host/ts", "ftp://host/ts", "not a url"}) {
    ut::Context context(text);
    http::URL ignored;
    CHECK(!http::parseURL(text, ignored));
  }
}

TEST("POST requests") {
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes body = {0x30, 0x03, 0x02, 0x01, 0x01};

  for (const char *mode : {"reply", "chunked"}) {
    ut::Context context(mode);
    harness::TestTSAServer server(tsa, mode);
    http::Response response;
    std::string error;
    // openssl ts -reply answers a request it cannot read with the status
    // rejection.
    REQUIRE(http::post(parse(server.getURL()), "application/timestamp-query",
                       body, 10, response, error) == http::POST_OK);
    CHECK_EQ(response.status, 200);
    CHECK_EQ(response.contentType, "application/timestamp-reply");
    REQUIRE(response.body.size() > 5);
    CHECK_EQ(response.body[0], 0x30);

    std::string request;
    REQUIRE(ut::readFile(tsa + "/request-1.der", request));
    CHECK(util::toBytes(request) == body);
    REQUIRE(ut::readFile(tsa + "/request-1.txt", request));
    CHECK_CONTAINS(request, "POST /ts HTTP/1.1\n");
    CHECK_CONTAINS(request, "Content-Type: application/timestamp-query\n");
    CHECK_CONTAINS(request, "Content-Length: 5\n");
    CHECK_CONTAINS(request,
                   "Host: " + server.getURL().substr(7, server.getURL().size() -
                                                            10) +
                       "\n");
    unlink((tsa + "/request-1.der").c_str());
  }

  harness::TestTSAServer server(tsa, "http:404");
  http::Response response;
  std::string error;
  REQUIRE(http::post(parse(server.getURL()), "text/plain", body, 10,
                     response, error) == http::POST_OK);
  CHECK_EQ(response.status, 404);
  CHECK_EQ(util::toString(response.body), "<!DOCTYPE html><html></html>");
}

TEST("POST requests that fail") {
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes body = {0x30, 0x00};
  http::Response response;
  std::string error;

  CHECK(http::post(parse("http://127.0.0.1:" + getClosedPort() + "/ts"),
                   "text/plain", body, 10, response,
                   error) == http::POST_FAILED);
  CHECK(http::post(parse("http://host.invalid/ts"), "text/plain", body, 10,
                   response, error) == http::POST_FAILED);

  {
    harness::TestTSAServer server(tsa, "close");
    CHECK(http::post(parse(server.getURL()), "text/plain", body, 10,
                     response, error) == http::POST_FAILED);
  }

  harness::TestTSAServer server(tsa, "sleep");
  const auto start = std::chrono::steady_clock::now();
  CHECK(http::post(parse(server.getURL()), "text/plain", body, 1, response,
                   error) == http::POST_TIMED_OUT);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}
