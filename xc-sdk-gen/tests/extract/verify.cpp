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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/verify.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "test-framework/test.h"

namespace {

// A source that fails after some bytes.
class FailingSource : public archive::Source {
public:
  uint64_t size() const override { return 20u << 20; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (offset >= (6u << 20)) {
      error = "disk error";
      return false;
    }

    memset(buffer, 0, size);
    return true;
  }
};

} // unnamed namespace

// SHA-1 of "abc" and of the empty message (FIPS 180-4), of a million "a"
// (the example of the same document).
TEST("the digest of a source is checked") {
  const std::string abc = "abc";
  const std::vector<uint8_t> bytes(abc.begin(), abc.end());
  archive::MemorySource source(bytes);
  std::string error;
  extract::Sha1Verifier verifier;
  REQUIRE(verifier.start(source,
                         "a9993e364706816aba3e25717850c26c9cd0d89d", error));
  CHECK(verifier.finish(error));

  // Upper case digits are accepted.
  REQUIRE(verifier.start(source,
                         "A9993E364706816ABA3E25717850C26C9CD0D89D", error));
  CHECK(verifier.finish(error));

  REQUIRE(verifier.start(source,
                         "a9993e364706816aba3e25717850c26c9cd0d89e", error));
  CHECK(!verifier.finish(error));
  CHECK_CONTAINS(error, "damaged");
  CHECK_CONTAINS(error, "a9993e364706816aba3e25717850c26c9cd0d89d");
}

TEST("a large source is read in pieces") {
  std::vector<uint8_t> bytes(1000000, 'a');
  archive::MemorySource source(bytes);
  std::string error;
  extract::Sha1Verifier verifier;
  REQUIRE(verifier.start(source,
                         "34aa973cd4c4daa4f61eeb2bdbad27316534016f", error));
  CHECK(verifier.finish(error));

  std::vector<uint8_t> empty;
  archive::MemorySource nothing(empty);
  REQUIRE(verifier.start(nothing,
                         "da39a3ee5e6b4b0d3255bfef95601890afd80709", error));
  CHECK(verifier.finish(error));
}

TEST("a read error is reported") {
  FailingSource source;
  std::string error;
  extract::Sha1Verifier verifier;
  REQUIRE(verifier.start(source, std::string(40, '0'), error));
  CHECK(!verifier.finish(error));
  CHECK_CONTAINS(error, "disk error");
}

TEST("cancel ends the thread before the end of the source") {
  std::vector<uint8_t> bytes(64u << 20, 0);
  archive::MemorySource source(bytes);
  std::string error;
  extract::Sha1Verifier verifier;
  REQUIRE(verifier.start(source, std::string(40, '0'), error));
  verifier.cancel();
  // Destroying it after a cancel is fine, and so is a second cancel.
  verifier.cancel();
}
