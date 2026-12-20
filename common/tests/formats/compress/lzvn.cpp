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

#include "common/formats/compress/lzvn.h"

#include <algorithm>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

bool decode(const Bytes &input, size_t capacity, Bytes &output,
            std::string &error) {
  output.assign(capacity, 0);
  size_t size = 0;
  const bool ok = compress::decodeLzvn(input.data(), input.size(),
                                       output.data(), output.size(), size,
                                       error);
  CHECK(size <= capacity);
  output.resize(std::min(size, capacity));
  return ok;
}

} // unnamed namespace

// The cases are written by scripts/fixtures/lzvn.py from lists of operations;
// the expected output is what applying the operations gives.
TEST("lzvn decodes the fixtures, every opcode and random streams") {
  size_t good = 0, bad = 0;

  for (const harness::Case &entry : harness::loadCases("lzvn")) {
    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    const bool ok = decode(entry.input, entry.expected.size() + 1, output,
                           error);
    CHECK_EQ(ok, entry.ok);

    if (entry.ok) {
      CHECK(output == entry.expected);
      good++;
    } else {
      CHECK(!error.empty());
      bad++;
    }
  }

  CHECK(good > 250);
  CHECK(bad > 40);
}

TEST("lzvn stops at a buffer that is too small, and fits an exact one") {
  for (const harness::Case &entry : harness::loadCases("lzvn")) {
    if (!entry.ok || entry.expected.empty())
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    REQUIRE(decode(entry.input, entry.expected.size(), output, error));
    CHECK(output == entry.expected);
    CHECK(!decode(entry.input, entry.expected.size() - 1, output, error));
    CHECK_CONTAINS(error, "too large");
    // What was written before the failure is the start of the output.
    CHECK(std::equal(output.begin(), output.end(), entry.expected.begin()));
  }
}

TEST("lzvn: a stream that is cut off fails at every length") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("lzvn")) {
    // The streams with bytes after the end opcode are left out: a cut that
    // is inside those bytes is a good stream.
    if (!entry.ok || entry.input.size() > 400 ||
        entry.name == "junk-after-end")
      continue;

    ut::Context context(entry.name);

    for (size_t length = 0; length < entry.input.size(); length++) {
      const Bytes cut(entry.input.begin(), entry.input.begin() + length);
      Bytes output;
      std::string error;
      CHECK(!decode(cut, 1u << 16, output, error));
      CHECK(!error.empty());
      checked++;
    }
  }

  CHECK(checked > 1000);
}

TEST("lzvn reports an empty input and an empty output") {
  Bytes output;
  std::string error;
  size_t size = 1;
  CHECK(!compress::decodeLzvn(nullptr, 0, nullptr, 0, size, error));
  CHECK_EQ(size, 0u);
  CHECK_CONTAINS(error, "truncated");
  const Bytes end = {0x06, 0, 0, 0, 0, 0, 0, 0};
  CHECK(compress::decodeLzvn(end.data(), end.size(), nullptr, 0, size, error));
  CHECK_EQ(size, 0u);
  // One literal byte into a buffer of no size.
  const Bytes one = {0xe1, 'a', 0x06, 0, 0, 0, 0, 0, 0, 0};
  CHECK(!compress::decodeLzvn(one.data(), one.size(), nullptr, 0, size, error));
  CHECK_CONTAINS(error, "too large");
}
