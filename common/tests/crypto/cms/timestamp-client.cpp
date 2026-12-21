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

#include "common/crypto/cms/timestamp-client.h"

#include <chrono>

#include "common/crypto/cms/cms.h"
#include "common/tests/harness/timestamps.h"
#include "test-framework/test.h"

namespace {

http::URL parse(const std::string &text) {
  http::URL url;
  REQUIRE(http::parseURL(text, url));
  return url;
}

cms::TimestampOutcome request(const std::string &tsa, const std::string &mode,
                              crypto::HashAlgorithm imprint,
                              util::Bytes *token = nullptr) {
  harness::TestTSAServer server(tsa, mode);
  util::Bytes local;
  std::string detail;
  const cms::TimestampOutcome outcome = cms::requestTimestamp(
      parse(server.getURL()), imprint, util::toBytes("a signature value"), 10,
      token ? *token : local, detail);
  return outcome;
}

} // unnamed namespace

TEST("the token of an authority, with a SHA-1 and a SHA-256 imprint") {
  const std::string tsa = harness::makeTestTSA();

  for (crypto::HashAlgorithm imprint : {crypto::SHA256, crypto::SHA1}) {
    ut::Context context(imprint == crypto::SHA1 ? "sha1" : "sha256");
    util::Bytes token;
    CHECK(request(tsa, "reply", imprint, &token) == cms::TIMESTAMP_OK);
    CHECK(!token.empty());
  }
}

TEST("the outcome for each failure of the authority") {
  const std::string tsa = harness::makeTestTSA();
  const struct {
    const char *mode;
    cms::TimestampOutcome outcome;
  } cases[] = {
      {"status:2", cms::TIMESTAMP_REJECTED},
      {"status:3", cms::TIMESTAMP_WAITING},
      {"status:4", cms::TIMESTAMP_REVOCATION_WARNING},
      {"status:5", cms::TIMESTAMP_REVOCATION_NOTIFICATION},
      {"status:9", cms::TIMESTAMP_UNKNOWN_STATUS},
      {"status:0", cms::TIMESTAMP_NO_TOKEN},
      {"http:404", cms::TIMESTAMP_UNAVAILABLE},
      {"garbage", cms::TIMESTAMP_UNAVAILABLE},
      {"close", cms::TIMESTAMP_UNAVAILABLE},
      {"badnonce", cms::TIMESTAMP_TOKEN_WRONG_NONCE},
      {"badimprint", cms::TIMESTAMP_TOKEN_WRONG_IMPRINT},
  };

  for (const auto &c : cases) {
    ut::Context context(c.mode);
    CHECK(request(tsa, c.mode, crypto::SHA256) == c.outcome);
  }
}

TEST("a slow authority times out and an unknown host is unavailable") {
  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "sleep");
  util::Bytes token;
  std::string detail;
  const auto start = std::chrono::steady_clock::now();
  CHECK(cms::requestTimestamp(parse(server.getURL()), crypto::SHA256,
                              util::toBytes("x"), 1, token, detail) ==
        cms::TIMESTAMP_TIMED_OUT);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
  CHECK(cms::requestTimestamp(parse("http://host.invalid/ts"), crypto::SHA256,
                              util::toBytes("x"), 1, token, detail) ==
        cms::TIMESTAMP_UNAVAILABLE);
}
