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

#include "compress/bzip2.h"

#include "harness/fixtures.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

// The cases are written by scripts/gen-fixtures.py with Python's bz2 and the
// bzip2 tool.
TEST("bzip2 decoder agrees with libbz2 on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("bzip2");
  size_t accepted = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    bool ok = compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                    output, 1 << 24, error);
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok) {
      CHECK(output == entry.expected);
      accepted++;
    }

    if (!ok)
      CHECK(!error.empty());
  }

  CHECK(accepted > 35);
  CHECK(cases.size() > 300);
}

TEST("bzip2 decoder into a buffer") {
  std::vector<harness::Case> cases = harness::loadCases("bzip2");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.expected.empty() || entry.expected.size() > 300000)
      continue;

    ut::Context context(entry.name);
    Bytes output(entry.expected.size());
    size_t size = 0;
    std::string error;
    REQUIRE(compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                  output.data(), output.size(), size, error));
    CHECK(output == entry.expected);
    CHECK_EQ(size, entry.expected.size());

    // One byte too little room is an error.
    Bytes small(entry.expected.size() - 1);
    CHECK(!compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                 small.data(), small.size(), size, error));
    CHECK_CONTAINS(error, "too large");
    checked++;
  }

  CHECK(checked > 20);
}

TEST("bzip2 decoder obeys the size limit of the vector form") {
  std::vector<harness::Case> cases = harness::loadCases("bzip2");

  for (const harness::Case &entry : cases) {
    if (entry.name != "zeros-l9")
      continue;

    Bytes output;
    std::string error;
    CHECK(!compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                 output, 1000000, error));
    CHECK(compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                output, 2000000, error));
    CHECK_EQ(output.size(), static_cast<size_t>(2000000));
  }
}
