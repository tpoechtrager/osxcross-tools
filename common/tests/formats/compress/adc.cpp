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

#include "common/formats/compress/adc.h"

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

// The cases come from the encoder in scripts/fixtures/adc.py.
TEST("adc decoder decodes the fixtures and refuses the broken ones") {
  std::vector<harness::Case> cases = harness::loadCases("adc");

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    // The output is as long as the expected data; room for one more byte
    // shows that nothing is written after the end.
    Bytes output(entry.expected.size() + 1, 0xaa);
    size_t size = 0;
    std::string error;
    bool ok = compress::decodeAdc(entry.input.data(), entry.input.size(),
                                  output.data(), output.size(), size, error);
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok) {
      CHECK_EQ(size, entry.expected.size());
      output.resize(size);
      CHECK(output == entry.expected);
    }

    if (!ok)
      CHECK(!error.empty());
  }
}

TEST("adc decoder refuses output that does not fit") {
  std::vector<harness::Case> cases = harness::loadCases("adc");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.expected.empty())
      continue;

    ut::Context context(entry.name);
    Bytes output(entry.expected.size() - 1);
    size_t size = 0;
    std::string error;
    CHECK(!compress::decodeAdc(entry.input.data(), entry.input.size(),
                               output.data(), output.size(), size, error));
    CHECK_CONTAINS(error, "too large");
    CHECK(size <= output.size());
    checked++;
  }

  CHECK(checked >= 5);
}
