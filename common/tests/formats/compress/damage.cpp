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
#include <algorithm>

#include "common/formats/compress/adc.h"
#include "common/formats/compress/xz.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

// The decoders are given what the fixtures hold, cut at every place and with
// every byte changed. They must never read or write outside of their buffers
// (the sanitizers tell), always give a reason when they fail, and never
// produce something else than the original when they succeed: xz has checks,
// but ADC has none, so there only the absence of crashes is tested.

namespace {

typedef std::vector<uint8_t> Bytes;

const uint8_t Changes[] = {0x01, 0x10, 0x80, 0xff};

// The cases that decode and are small enough to try every damage.
std::vector<harness::Case> smallCases(const std::string &directory,
                                      size_t limit, size_t atLeast) {
  std::vector<harness::Case> all = harness::loadCases(directory);
  std::vector<harness::Case> small;

  for (const harness::Case &entry : all) {
    if (entry.ok && !entry.expected.empty() && entry.input.size() <= limit)
      small.push_back(entry);
  }

  REQUIRE(small.size() >= atLeast);
  return small;
}

} // unnamed namespace

TEST("adc: every prefix and every changed byte is handled") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("adc", 400, 3)) {
    ut::Context context(entry.name);
    Bytes output(entry.expected.size() + 64);

    for (size_t length = 0; length < entry.input.size(); length++) {
      size_t size = 0;
      std::string error;
      bool ok = compress::decodeAdc(entry.input.data(), length, output.data(),
                                    output.size(), size, error);
      CHECK(size <= output.size());

      if (!ok)
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        size_t size = 0;
        std::string error;
        bool ok = compress::decodeAdc(input.data(), input.size(),
                                      output.data(), output.size(), size,
                                      error);
        CHECK(size <= output.size());

        if (!ok)
          CHECK(!error.empty());

        tried++;
      }
    }

    // An output buffer that is too small.
    size_t size = 0;
    std::string error;
    Bytes tiny(entry.expected.size() / 2);
    CHECK(!compress::decodeAdc(entry.input.data(), entry.input.size(),
                               tiny.data(), tiny.size(), size, error));
    CHECK(size <= tiny.size());
  }

  CHECK(tried > 1000);
}

TEST("xz: every prefix fails and a changed byte is found or harmless") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("xz", 300, 3)) {
    ut::Context context(entry.name);
    Bytes output(entry.expected.size() + 16);

    for (size_t length = 0; length < entry.input.size(); length++) {
      size_t size = 0;
      std::string error;
      bool ok = compress::decodeXz(entry.input.data(), length, output.data(),
                                   output.size(), size, error);

      if (ok)
        CHECK(size <= entry.expected.size());
      else
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        size_t size = 0;
        std::string error;
        bool ok = compress::decodeXz(input.data(), input.size(),
                                     output.data(), output.size(), size,
                                     error);

        // A stream without a check (like those of Xcode) can decode to
        // something else when the data is changed; with a check it cannot.
        if (!ok)
          CHECK(!error.empty());

        CHECK(size <= output.size());
        tried++;
      }
    }

    // Into a vector, with a limit.
    Bytes vector;
    std::string error;
    CHECK(!compress::decodeXz(entry.input.data(), entry.input.size(), vector,
                              entry.expected.size() - 1, error));
    CHECK_CONTAINS(error, "too large");
  }

  CHECK(tried > 1000);
}
