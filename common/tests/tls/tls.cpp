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

#include <algorithm>
#include <chrono>
#include <functional>

#include "common/base/http/http.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/web-server.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The tests run with each backend that is compiled in: with ENABLE_MBEDTLS=1,
// these are both.

namespace {

const char *const Hello = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";

// The proxies of the user do not matter to the tests.
struct Environment {
  Environment()
      : proxy("https_proxy", nullptr), upperProxy("HTTPS_PROXY", nullptr) {}

  ut::ScopedEnv proxy, upperProxy;
};

// Runs the test with each backend and the roots in 'roots'.
void forEachBackend(const std::string &roots,
                    const std::function<void()> &test) {
  if (tls::getBackends().empty())
    SKIP("built without TLS");

  const Environment environment;
  ut::ScopedEnv file("SSL_CERT_FILE", roots.c_str());

  for (const tls::Backend *backend : tls::getBackends()) {
    ut::Context context(backend->getName());
    ut::ScopedEnv name("OSXCROSS_TOOLS_TLS", backend->getName());
    test();
  }
}

struct Exchange {
  explicit Exchange(const std::string &url, int seconds = 20)
      : result(http::RESULT_FAILED), seconds(seconds) {
    REQUIRE(http::parseURL(url, request.url));
  }

  http::Result send() {
    error.clear();
    result = http::send(request, &tls::getConnector(),
                        http::Clock::now() + std::chrono::seconds(seconds),
                        response, error);
    return result;
  }

  http::Request request;
  http::Response response;
  http::Result result;
  std::string error;
  int seconds;
};

std::string makeResponse(const std::string &text) {
  const std::string path = ut::tmpDir() + "/response";
  REQUIRE(ut::writeFile(path, text));
  return path;
}

// The bytes that the server sends in the mode "large".
util::Bytes makePattern(size_t size) {
  util::Bytes data(size);

  for (size_t i = 0; i < size; ++i)
    data[i] = static_cast<uint8_t>(i % (251 * 200) % 251);

  return data;
}

class DataSource : public http::BodySource {
public:
  explicit DataSource(const util::Bytes &data) : data(data), at(0) {}

  bool read(char *buffer, size_t size, size_t &count, std::string &) override {
    count = std::min(size, data.size() - at);
    std::copy(data.begin() + static_cast<ptrdiff_t>(at),
              data.begin() + static_cast<ptrdiff_t>(at + count), buffer);
    at += count;
    return true;
  }

private:
  const util::Bytes &data;
  size_t at;
};

} // unnamed namespace

TEST("valid connections") {
  const std::string pki = harness::makeWebPKI();
  const std::string mode = "file:" + makeResponse(Hello);

  std::vector<std::string> versions = harness::getTLSVersions();
  versions.push_back("");

  forEachBackend(pki + "/ca.pem", [&] {
    for (const std::string &version : versions) {
      ut::Context context(version);
      harness::WebServer server(mode, pki + "/good.pem", version);
      Exchange exchange(server.getURL("/path"));
      exchange.request.headers = {{"Authorization", "Bearer x"}};
      CHECK_EQ(exchange.send(), http::RESULT_OK);
      CHECK_EQ(exchange.error, "");
      CHECK_EQ(util::toString(exchange.response.body), "hello");
      CHECK_EQ(server.getRequest(), "GET /path HTTP/1.1\nHost: localhost:" +
                                        server.getPort() +
                                        "\nAuthorization: Bearer x\n"
                                        "Connection: close\n\n");
    }
  });
}

TEST("certificates that are not valid") {
  const std::string pki = harness::makeWebPKI();
  const std::string mode = "file:" + makeResponse(Hello);

  for (const std::string &version : harness::getTLSVersions()) {
    ut::Context context(version);
    harness::WebServer good(mode, pki + "/good.pem", version);
    harness::WebServer wrong(mode, pki + "/wrong.pem", version);
    harness::WebServer expired(mode, pki + "/expired.pem", version);
    const auto refuse = [&](const harness::WebServer &server) {
      Exchange exchange(server.getURL());
      exchange.request.headers = {{"Authorization", "Bearer secret"}};
      CHECK_EQ(exchange.send(), http::RESULT_UNTRUSTED);
      CHECK_CONTAINS(exchange.error,
                     "localhost: the certificate of the server is not valid: ");
      // Not even the head of the request.
      CHECK_EQ(server.getRequest(), "");
    };

    forEachBackend(pki + "/ca.pem", [&] {
      refuse(wrong);
      refuse(expired);
    });
    forEachBackend(pki + "/other-ca.pem", [&] { refuse(good); });
  }
}

TEST("a server with TLS 1.1 only") {
  const std::string pki = harness::makeWebPKI();
  harness::WebServer server("file:" + makeResponse(Hello), pki + "/good.pem",
                            "1.1");

  forEachBackend(pki + "/ca.pem", [&] {
    Exchange exchange(server.getURL());
    const http::Result result = exchange.send();
    CHECK(result == http::RESULT_FAILED || result == http::RESULT_CUT_OFF);
    CHECK_EQ(server.getRequest(), "");
  });
}

TEST("a server without TLS") {
  harness::WebServer server("file:" + makeResponse(Hello));
  const std::string pki = harness::makeWebPKI();

  forEachBackend(pki + "/ca.pem", [&] {
    Exchange exchange("https://localhost:" + server.getPort() + "/", 3);
    CHECK(exchange.send() != http::RESULT_OK);
    CHECK_EQ(server.getRequest(), "");
  });
}

TEST("connections that are cut off") {
  const std::string pki = harness::makeWebPKI();
  const std::string head = "HTTP/1.1 200 OK\r\n";

  for (const std::string &version : harness::getTLSVersions()) {
    ut::Context context(version);

    // In the middle of the body, and where only the end of TLS tells that the
    // body is complete.
    for (const std::string &text :
         {head + "Content-Length: 100\r\n\r\nhello", head + "\r\nhello"}) {
      ut::Context textContext(text);
      harness::WebServer server("cut:" + makeResponse(text),
                                pki + "/good.pem", version);
      forEachBackend(pki + "/ca.pem", [&] {
        Exchange exchange(server.getURL());
        CHECK_EQ(exchange.send(), http::RESULT_CUT_OFF);
        CHECK_CONTAINS(exchange.error, "cannot read the response: ");
      });
    }

    // The end of TLS ends the body.
    harness::WebServer server("file:" + makeResponse(head + "\r\nhello"),
                              pki + "/good.pem", version);
    forEachBackend(pki + "/ca.pem", [&] {
      Exchange exchange(server.getURL());
      CHECK_EQ(exchange.send(), http::RESULT_OK);
      CHECK_EQ(util::toString(exchange.response.body), "hello");
    });
  }
}

TEST("timeouts") {
  const std::string pki = harness::makeWebPKI();
  const auto run = [&](const std::string &mode, const char *error) {
    ut::Context context(mode);

    forEachBackend(pki + "/ca.pem", [&] {
      harness::WebServer server(mode, pki + "/good.pem");
      Exchange exchange(server.getURL(), 1);
      exchange.request.maxResponseSize = UINT64_MAX;
      const http::Clock::time_point start = http::Clock::now();
      CHECK_EQ(exchange.send(), http::RESULT_TIMED_OUT);
      CHECK_EQ(exchange.error, error);
      CHECK(http::Clock::now() - start < std::chrono::seconds(5));
    });
  };

  run("silent", "localhost: the TLS handshake timed out");
  run("sleep", "the response timed out");
  run("endless", "the response timed out");
}

TEST("large bodies") {
  const std::string pki = harness::makeWebPKI();
  const size_t size = 5000003;
  const util::Bytes data = makePattern(size);

  for (const std::string &version : harness::getTLSVersions()) {
    ut::Context context(version);
    harness::WebServer server("large:" + std::to_string(size),
                              pki + "/good.pem", version);
    int count = 0;

    forEachBackend(pki + "/ca.pem", [&] {
      Exchange exchange(server.getURL(), 60);
      DataSource source(data);
      exchange.request.method = "PUT";
      exchange.request.source = &source;
      exchange.request.sourceSize = size;
      exchange.request.maxResponseSize = size;
      CHECK_EQ(exchange.send(), http::RESULT_OK);
      CHECK_EQ(exchange.error, "");
      CHECK(exchange.response.body == data);
      CHECK_EQ(server.getBody(++count),
               std::to_string(size) + " " +
                   util::toHex(crypto::hash(crypto::SHA256, data)));
    });
  }
}

TEST("secret headers reach only the server of the request") {
  const std::string pki = harness::makeWebPKI();
  harness::WebServer other("file:" + makeResponse(Hello), pki + "/good.pem");
  const std::string redirect = ut::tmpDir() + "/redirect";
  REQUIRE(ut::writeFile(redirect, "HTTP/1.1 302 Found\r\nLocation: " +
                                      other.getURL() +
                                      "\r\nContent-Length: 0\r\n\r\n"));

  forEachBackend(pki + "/ca.pem", [&] {
    harness::WebServer server("file:" + redirect, pki + "/good.pem");
    harness::WebServer proxy("proxy");
    ut::ScopedEnv variable(
        "https_proxy", ("http://127.0.0.1:" + proxy.getPort()).c_str());
    ut::ScopedEnv list("no_proxy", nullptr);
    ut::ScopedEnv upperList("NO_PROXY", nullptr);
    Exchange exchange(server.getURL());
    exchange.request.headers = {{"Authorization", "Bearer secret"}};
    CHECK_EQ(exchange.send(), http::RESULT_OK);
    CHECK_EQ(exchange.response.status, 302);
    CHECK_CONTAINS(server.getRequest(), "Authorization: Bearer secret\n");
    CHECK_CONTAINS(proxy.getRequest(), "CONNECT localhost:");
    CHECK(proxy.getRequest().find("secret") == std::string::npos);
    CHECK_EQ(other.getRequest(), "");

    // The next request does not have them.
    Exchange next(server.getURL());
    CHECK_EQ(next.send(), http::RESULT_OK);
    CHECK(server.getRequest(2).find("secret") == std::string::npos);
  });
}

TEST("files with root certificates") {
  const std::string pki = harness::makeWebPKI();
  const std::string empty = ut::tmpDir() + "/empty.pem";
  const std::string damaged = ut::tmpDir() + "/damaged.pem";
  const std::string many = ut::tmpDir() + "/many.pem";
  std::string root, other;
  REQUIRE(ut::readFile(pki + "/ca.pem", root));
  REQUIRE(ut::readFile(pki + "/other-ca.pem", other));
  const std::string bad = "-----BEGIN CERTIFICATE-----\nMAA=\n"
                          "-----END CERTIFICATE-----\n";
  REQUIRE(ut::writeFile(empty, "# no certificates\n"));
  REQUIRE(ut::writeFile(damaged, bad));
  REQUIRE(ut::writeFile(many, "text\n" + other + bad + "# text\n" + root));
  harness::WebServer server("file:" + makeResponse(Hello), pki + "/good.pem");

  // Never the roots of the system instead.
  for (const std::string &file : {empty, ut::tmpDir() + "/missing.pem"}) {
    forEachBackend(file, [&] {
      Exchange exchange(server.getURL());
      CHECK_EQ(exchange.send(), http::RESULT_FAILED);
      CHECK_EQ(exchange.error,
               "SSL_CERT_FILE: cannot read certificates from " + file);
    });
  }

  forEachBackend(damaged, [&] {
    Exchange exchange(server.getURL());
    CHECK_EQ(exchange.send(), http::RESULT_FAILED);
    CHECK_EQ(exchange.error, "localhost: cannot read the root certificates");
  });
  forEachBackend(many, [&] {
    Exchange exchange(server.getURL());
    CHECK_EQ(exchange.send(), http::RESULT_OK);
    CHECK_EQ(exchange.error, "");
  });
}

TEST("the choice of the backend") {
  std::string error;

  if (tls::getBackends().empty()) {
    CHECK(!tls::getBackend(error));
    CHECK_CONTAINS(error, "this program was built without TLS (");
    CHECK_CONTAINS(error, "); https needs a build with OpenSSL or Mbed TLS");
    CHECK(!tls::getConnector().isAvailable(error));
    return;
  }

  {
    ut::ScopedEnv none("OSXCROSS_TOOLS_TLS", nullptr);
    CHECK_EQ(tls::getBackend(error), tls::getBackends().front());
  }

  for (const tls::Backend *backend : tls::getBackends()) {
    ut::ScopedEnv name("OSXCROSS_TOOLS_TLS", backend->getName());
    CHECK_EQ(tls::getBackend(error), backend);
    CHECK(!backend->getLibraryVersion().empty());
  }

  ut::ScopedEnv unknown("OSXCROSS_TOOLS_TLS", "OpenSSL");
  CHECK(!tls::getBackend(error));
  CHECK_EQ(error, "OSXCROSS_TOOLS_TLS: the TLS backend 'OpenSSL' is not "
                  "compiled in");
  Exchange exchange("https://localhost:1/");
  CHECK_EQ(exchange.send(), http::RESULT_FAILED);
  CHECK_EQ(exchange.error, error);
}
