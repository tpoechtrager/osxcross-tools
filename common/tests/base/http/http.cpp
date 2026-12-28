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

#include <algorithm>
#include <chrono>
#include <cstring>

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/web-server.h"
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

http::Clock::time_point after(int seconds) {
  return http::Clock::now() + std::chrono::seconds(seconds);
}

// Stands for TLS: the stream is the bare connection.
class FakeConnector : public http::Connector {
public:
  bool isAvailable(std::string &) override { return true; }

  http::Result connect(platform::Connection &connection,
                       const std::string &host,
                       http::Clock::time_point deadline,
                       std::unique_ptr<http::Stream> &stream,
                       std::string &) override {
    hosts += host + "\n";
    lastDeadline = deadline;
    stream = http::makePlainStream(connection);
    return http::RESULT_OK;
  }

  std::string hosts;
  http::Clock::time_point lastDeadline;
};

// Stands for a connection that breaks while the request is written, with a
// response that has arrived before.
class BreakingConnector : public FakeConnector {
public:
  explicit BreakingConnector(const std::string &response)
      : response(response) {}

  http::Result connect(platform::Connection &, const std::string &,
                       http::Clock::time_point,
                       std::unique_ptr<http::Stream> &stream,
                       std::string &) override {
    stream.reset(new BreakingStream(response));
    return http::RESULT_OK;
  }

private:
  class BreakingStream : public http::Stream {
  public:
    explicit BreakingStream(const std::string &response)
        : response(response) {}

    http::Result read(char *buffer, size_t size, size_t &count,
                      http::Clock::time_point, std::string &) override {
      count = response.copy(buffer, size);
      response.erase(0, count);
      return http::RESULT_OK;
    }

    http::Result write(const char *, size_t size, http::Clock::time_point,
                       std::string &error) override {
      written += size;
      error = "broken pipe";
      return written < 100000 ? http::RESULT_OK : http::RESULT_FAILED;
    }

    http::Result close(http::Clock::time_point, std::string &) override {
      return http::RESULT_OK;
    }

  private:
    std::string response;
    size_t written = 0;
  };

  const std::string response;
};

// 'size' bytes in parts of odd sizes.
class PatternSource : public http::BodySource {
public:
  explicit PatternSource(uint64_t size) : left(size) {}

  bool read(char *buffer, size_t size, size_t &count,
            std::string &error) override {
    if (fail) {
      error = "cannot read the file";
      return false;
    }

    count = static_cast<size_t>(
        std::min<uint64_t>(std::min<uint64_t>(size, 12345), left));
    memset(buffer, 'a', count);
    left -= count;
    return true;
  }

  uint64_t left;
  bool fail = false;
};

// Writes the response for a server of the mode "file" and returns the mode.
std::string makeResponse(const std::string &text,
                         const std::string &mode = "file") {
  const std::string path = ut::tmpDir() + "/response-" + mode;
  REQUIRE(ut::writeFile(path, text));
  return mode + ":" + path;
}

const char *const Hello = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";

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

  CHECK(!url.secure);

  url = parse("HTTPS://timestamp.example/ts?a");
  CHECK(url.secure);
  CHECK_EQ(url.host, "timestamp.example");
  CHECK_EQ(url.port, "443");
  CHECK_EQ(url.path, "/ts?a");
  CHECK_EQ(url.hostHeader, "timestamp.example");

  url = parse("https://host:000443/");
  CHECK_EQ(url.port, "443");
  CHECK_EQ(url.hostHeader, "host:000443");

  for (const char *text :
       {"", "none", "https://", "https:/host/", "httpss://host/", "http://",
        "http:///ts", "http://host:x/ts",
        "http://host:000/ts", "http://host:65536/ts", "http://[::1/ts",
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
                       body, 10, response, error) == http::RESULT_OK);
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
                     response, error) == http::RESULT_OK);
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
                   error) == http::RESULT_FAILED);
  CHECK(http::post(parse("http://host.invalid/ts"), "text/plain", body, 10,
                   response, error) == http::RESULT_FAILED);

  {
    harness::TestTSAServer server(tsa, "close");
    CHECK(http::post(parse(server.getURL()), "text/plain", body, 10,
                     response, error) == http::RESULT_CUT_OFF);
  }

  harness::TestTSAServer server(tsa, "sleep");
  const auto start = std::chrono::steady_clock::now();
  CHECK(http::post(parse(server.getURL()), "text/plain", body, 1, response,
                   error) == http::RESULT_TIMED_OUT);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}

TEST("GET and PUT requests") {
  harness::WebServer server(makeResponse(Hello));
  http::Request request;
  http::Response response;
  std::string error;
  request.url = parse(server.getURL("/a?b=c"));
  request.headers = {{"Authorization", "Bearer x"}, {"X-Empty", ""}};
  REQUIRE(http::send(request, nullptr, after(20), response, error) ==
          http::RESULT_OK);
  CHECK_EQ(util::toString(response.body), "hello");
  CHECK_EQ(server.getRequest(1), "GET /a?b=c HTTP/1.1\n"
                                 "Host: localhost:" + server.getPort() + "\n"
                                 "Authorization: Bearer x\n"
                                 "X-Empty: \n"
                                 "Connection: close\n\n");

  const size_t size = 3000001;
  PatternSource source(size);
  request.method = "PUT";
  request.headers.clear();
  request.source = &source;
  request.sourceSize = size;
  REQUIRE(http::send(request, nullptr, after(20), response, error) ==
          http::RESULT_OK);
  CHECK_CONTAINS(server.getRequest(2), "Content-Length: 3000001\n");
  // head -c 3000001 /dev/zero | tr '\0' a | sha256sum
  CHECK_EQ(server.getBody(2), "3000001 71b1401c2645810a611615bae0fce7b3"
                              "08f0ed904a54af8ec8be0fe435581611");

  // The source ends early or fails: the server never gets a whole request.
  request.sourceSize = 10;
  CHECK_EQ(http::send(request, nullptr, after(20), response, error),
           http::RESULT_FAILED);
  CHECK_EQ(error, "cannot send the request: the data ended too early");
  source.fail = true;
  CHECK_EQ(http::send(request, nullptr, after(20), response, error),
           http::RESULT_FAILED);
  CHECK_EQ(error, "cannot send the request: cannot read the file");
}

TEST("requests that are not valid") {
  http::Request request;
  http::Response response;
  std::string error;
  const auto send = [&] {
    CHECK_EQ(http::send(request, nullptr, after(5), response, error),
             http::RESULT_FAILED);
    return error;
  };
  request.url = parse("http://127.0.0.1:1/a b");
  CHECK_EQ(send(), "invalid characters in the URL");
  request.url = parse("http://127.0.0.1:1/a\r\nX: y");
  CHECK_EQ(send(), "invalid characters in the URL");
  request.url = parse("http://127.0.0.1:1/");
  request.method = "HEAD";
  CHECK_EQ(send(), "invalid HTTP method");
  request.method = "GET";

  // The value may be a secret, so that it is not in the message.
  request.headers = {{"Authorization", "secret\r\nX: y"}};
  CHECK_EQ(send(), "invalid HTTP header Authorization");
  request.headers = {{"Content-length", "1"}};
  CHECK_EQ(send(), "invalid HTTP header Content-length");
  request.headers = {{"a: b", "1"}};
  CHECK_EQ(send(), "invalid HTTP header a: b");
}

// Without the check of the end time, these run until the server or the source
// gives up after 10 seconds.
TEST("exchanges that never end") {
  class SlowSink : public http::BodySink {
  public:
    // Slower than the server, so that data is always there.
    bool write(const char *, size_t, std::string &) override {
      usleep(2000);
      return true;
    }
  };

  class EndlessSource : public http::BodySource {
  public:
    bool read(char *buffer, size_t size, size_t &count,
              std::string &error) override {
      error = "10 seconds are over";
      memset(buffer, 'a', size);
      count = size;
      return http::Clock::now() < end;
    }

    const http::Clock::time_point end = after(10);
  };

  const auto run = [](const std::string &mode, http::Request &request) {
    harness::WebServer server(mode);
    http::Response response;
    std::string error;
    request.url = parse(server.getURL());
    CHECK_EQ(http::send(request, nullptr, after(1), response, error),
             http::RESULT_TIMED_OUT);
    return error;
  };

  SlowSink sink;
  http::Request get;
  get.sink = &sink;
  get.maxResponseSize = UINT64_MAX;
  CHECK_EQ(run("endless", get), "the response timed out");

  EndlessSource source;
  http::Request put;
  put.method = "PUT";
  put.source = &source;
  put.sourceSize = UINT64_MAX;
  CHECK_EQ(run(makeResponse(Hello), put), "the request timed out");
}

TEST("a transfer that stops, and one that is only slow") {
  http::Request request;
  http::Response response;
  std::string error;
  request.stallSeconds = 1;

  {
    harness::WebServer server("sleep");
    request.url = parse(server.getURL());
    const http::Clock::time_point start = http::Clock::now();
    CHECK_EQ(http::send(request, nullptr, after(60), response, error),
             http::RESULT_TIMED_OUT);
    CHECK_EQ(error, "the response timed out");
    CHECK(http::Clock::now() - start < std::chrono::seconds(20));
    // The server has the request, although there is no response.
    CHECK(response.wasSent);
  }

  // Longer than the limit, but data arrives all the time.
  harness::WebServer server("endless");
  request.url = parse(server.getURL());
  request.maxResponseSize = UINT64_MAX;
  const http::Clock::time_point start = http::Clock::now();
  CHECK_EQ(http::send(request, nullptr, after(3), response, error),
           http::RESULT_TIMED_OUT);
  CHECK(http::Clock::now() - start > std::chrono::milliseconds(2900));

  // Nothing was sent.
  request.url = parse("http://127.0.0.1:" + getClosedPort() + "/");
  CHECK_EQ(http::send(request, nullptr, after(5), response, error),
           http::RESULT_FAILED);
  CHECK(!response.wasSent);
}

TEST("a proxy or a TLS handshake that stops") {
  FakeConnector connector;
  http::Request request;
  http::Response response;
  std::string error;
  request.stallSeconds = 1;

  {
    ut::ScopedEnv list("no_proxy", nullptr);
    ut::ScopedEnv upperList("NO_PROXY", nullptr);
    harness::WebServer proxy("silent");
    ut::ScopedEnv variable("https_proxy",
                           ("127.0.0.1:" + proxy.getPort()).c_str());
    request.url = parse("https://host.invalid/");
    // The server gives up after 60 seconds.
    CHECK_EQ(http::send(request, &connector, after(3600), response, error),
             http::RESULT_TIMED_OUT);
    CHECK_CONTAINS(error, "the response timed out");
    CHECK(!response.wasSent);
  }

  ut::ScopedEnv list("no_proxy", "*");
  harness::WebServer server(makeResponse(Hello));
  request.url = parse("https://localhost:" + server.getPort() + "/");
  CHECK_EQ(http::send(request, &connector, after(3600), response, error),
           http::RESULT_OK);
  CHECK(connector.lastDeadline <= after(1));
}

TEST("redirects are not followed") {
  harness::WebServer target(makeResponse(Hello));
  harness::WebServer server(makeResponse("HTTP/1.1 307 Moved\r\nLocation: " +
                                             target.getURL() +
                                             "\r\nContent-Length: 0\r\n\r\n",
                                         "pieces"));
  http::Request request;
  http::Response response;
  std::string error;
  request.url = parse(server.getURL());
  request.headers = {{"Authorization", "Bearer secret"}};
  REQUIRE(http::send(request, nullptr, after(20), response, error) ==
          http::RESULT_OK);
  CHECK_EQ(response.status, 307);
  CHECK_EQ(response.getHeader("Location"), target.getURL());
  CHECK_EQ(target.getRequest(1), "");
}

TEST("a server that answers before the end of the request") {
  harness::WebServer server("refuse");
  http::Request request;
  http::Response response;
  std::string error;
  PatternSource source(50 * 1000 * 1000);
  request.method = "PUT";
  request.url = parse(server.getURL());
  request.source = &source;
  request.sourceSize = source.left;
  const http::Result result =
      http::send(request, nullptr, after(20), response, error);

  // The reset of the connection may drop the answer.
  if (result == http::RESULT_OK)
    CHECK_EQ(response.status, 403);
  else
    CHECK_CONTAINS(error, "cannot send the request: ");
}

TEST("only a refusal counts if the request was not sent as a whole") {
  ut::ScopedEnv list("no_proxy", "*");
  harness::WebServer server("silent");
  const struct {
    const char *status;
    http::Result result;
  } cases[] = {
      {"200", http::RESULT_FAILED},
      {"204", http::RESULT_FAILED},
      {"307", http::RESULT_OK},
      {"403", http::RESULT_OK},
      {"503", http::RESULT_OK},
  };

  for (const auto &test : cases) {
    ut::Context context(test.status);
    BreakingConnector connector("HTTP/1.1 " + std::string(test.status) +
                                " Status\r\nContent-Length: 0\r\n\r\n");
    PatternSource source(1000 * 1000);
    http::Request request;
    http::Response response;
    std::string error;
    request.method = "PUT";
    request.url = parse("https://localhost:" + server.getPort() + "/");
    request.source = &source;
    request.sourceSize = source.left;
    CHECK_EQ(http::send(request, &connector, after(20), response, error),
             test.result);
    CHECK(response.wasSent);

    if (test.result == http::RESULT_OK) {
      CHECK_EQ(std::to_string(response.status), test.status);
    } else {
      CHECK_EQ(response.status, 0);
      CHECK_EQ(error, "cannot send the request: broken pipe");
    }
  }
}

TEST("https without TLS, and with an IP address") {
  http::Response response;
  std::string error;
  FakeConnector connector;
  CHECK_EQ(http::post(parse("https://localhost:1/"), "a", util::Bytes(), 5,
                      response, error),
           http::RESULT_FAILED);
  CHECK_EQ(error, "https is not supported here");

  for (const char *host : {"127.0.0.1", "[::1]", "127.1", "2130706433",
                           "0x7f.0.0.0X1", "127.0.0.1:443"}) {
    ut::Context context(host);
    CHECK_EQ(http::post(parse("https://" + std::string(host)), "a",
                        util::Bytes(), 5, response, error, &connector),
             http::RESULT_FAILED);
    CHECK_CONTAINS(error, "https needs a host name, not an IP address");
  }

  for (const char *host : {"b\xc3\xbc" "cher.example", "a%62.example",
                           "a b.example", "*.example", "a\\b"}) {
    ut::Context context(host);
    CHECK_EQ(http::post(parse("https://" + std::string(host)), "a",
                        util::Bytes(), 5, response, error, &connector),
             http::RESULT_FAILED);
    CHECK_CONTAINS(error, "invalid characters in the URL");
  }

  CHECK_EQ(connector.hosts, "");
}

TEST("the choice of the proxy") {
  ut::ScopedEnv upper("HTTPS_PROXY", "http://upper.example:1");
  ut::ScopedEnv lower("https_proxy", nullptr);
  ut::ScopedEnv upperList("NO_PROXY", nullptr);
  ut::ScopedEnv list("no_proxy", nullptr);
  ut::ScopedEnv plain("http_proxy", nullptr);
  http::Proxy proxy;
  std::string error;
  const auto find = [&](const std::string &url) {
    return http::findProxy(parse(url), proxy, error)
               ? proxy.host + ":" + proxy.port + ":" + proxy.authorization
               : error;
  };

  CHECK_EQ(find("http://a.example/"), "::");
  CHECK_EQ(find("https://a.example/"), "upper.example:1:");
  ut::ScopedEnv set("https_proxy", "http://us%40er:p%3Aw@proxy.example/");
  // printf 'us@er:p:w' | base64
  CHECK_EQ(find("https://a.example/"),
           "proxy.example:80:Basic dXNAZXI6cDp3");

  ut::ScopedEnv names("no_proxy",
                      "b.example, .c.example,D.example:444,,e.example:x");
  CHECK_EQ(find("https://b.example/"), "::");
  CHECK_EQ(find("https://A.B.example/"), "::");
  CHECK_EQ(find("https://a.c.example/"), "::");
  CHECK_EQ(find("https://d.example:444/"), "::");
  CHECK_EQ(find("https://d.example:0444/"), "::");
  for (const char *url : {"https://d.example/", "https://ab.example/",
                          "https://example/", "https://e.example/"}) {
    ut::Context context(url);
    CHECK_CONTAINS(find(url), "proxy.example");
  }

  ut::ScopedEnv all("no_proxy", "*");
  CHECK_EQ(find("https://a.example/"), "::");
  ut::ScopedEnv none("no_proxy", nullptr);

  // An unusable proxy is an error, not a direct connection. Its password is
  // not shown.
  for (const char *value :
       {"https://user:secret@proxy.example", "socks5://proxy.example",
        "http://", "proxy.example:x"}) {
    ut::Context context(value);
    ut::ScopedEnv bad("https_proxy", value);
    CHECK_EQ(find("https://a.example/"),
             "https_proxy: only proxies with http://host:port are supported");
  }

  ut::ScopedEnv bad("https_proxy", "http://a%zz@proxy.example");
  CHECK_EQ(find("https://a.example/"), "https_proxy: invalid user or password");

  // http has a variable of its own.
  ut::ScopedEnv http("http_proxy", "plain.example:8");
  CHECK_EQ(find("http://a.example/"), "plain.example:8:");
  ut::ScopedEnv refused("http_proxy", "socks5://proxy.example");
  CHECK_EQ(find("http://a.example/"),
           "http_proxy: only proxies with http://host:port are supported");
  ut::ScopedEnv skip("no_proxy", "a.example");
  CHECK_EQ(find("http://a.example/"), "::");
}

TEST("http requests are sent to the proxy with their whole URL") {
  harness::WebServer server(makeResponse(Hello));
  harness::WebServer proxy("proxy");
  const std::string address = "http://user:word@127.0.0.1:" + proxy.getPort();
  ut::ScopedEnv list("no_proxy", nullptr);
  ut::ScopedEnv upperList("NO_PROXY", nullptr);
  ut::ScopedEnv variable("http_proxy", address.c_str());
  http::Request request;
  http::Response response;
  std::string error;
  const std::string host = "host.invalid:" + server.getPort();
  request.url = parse("http://" + host + "/path");
  REQUIRE(http::send(request, nullptr, after(20), response, error) ==
          http::RESULT_OK);
  CHECK_EQ(util::toString(response.body), "hello");
  CHECK_EQ(proxy.getRequest(1),
           "GET http://" + host + "/path HTTP/1.1\nHost: " + host +
               "\nProxy-Authorization: Basic dXNlcjp3b3Jk\n"
               "Connection: close\n\n");
}

TEST("requests through a proxy") {
  harness::WebServer server(makeResponse(Hello));
  harness::WebServer proxy("proxy");
  const std::string address = "http://user:word@127.0.0.1:" + proxy.getPort();
  ut::ScopedEnv list("no_proxy", nullptr);
  ut::ScopedEnv upperList("NO_PROXY", nullptr);
  ut::ScopedEnv variable("https_proxy", address.c_str());
  FakeConnector connector;
  http::Request request;
  http::Response response;
  std::string error;
  request.url = parse("https://host.invalid:" + server.getPort() + "/path");
  request.headers = {{"Authorization", "Bearer secret"}};
  REQUIRE(http::send(request, &connector, after(20), response, error) ==
          http::RESULT_OK);
  CHECK_EQ(util::toString(response.body), "hello");
  CHECK_EQ(connector.hosts, "host.invalid\n");
  // Neither of the two sees the headers for the other.
  const std::string target = "host.invalid:" + server.getPort();
  CHECK_EQ(proxy.getRequest(1), "CONNECT " + target + " HTTP/1.1\nHost: " +
                                    target +
                                    "\nProxy-Authorization: Basic "
                                    "dXNlcjp3b3Jk\n\n");
  CHECK_EQ(server.getRequest(1), "GET /path HTTP/1.1\nHost: " + target +
                                     "\nAuthorization: Bearer secret\n"
                                     "Connection: close\n\n");

  harness::WebServer refusing("proxy:407");
  ut::ScopedEnv other("https_proxy",
                      ("127.0.0.1:" + refusing.getPort()).c_str());
  CHECK_EQ(http::send(request, &connector, after(20), response, error),
           http::RESULT_FAILED);
  CHECK_EQ(error, "the proxy 127.0.0.1 refused the connection: status 407");
}
