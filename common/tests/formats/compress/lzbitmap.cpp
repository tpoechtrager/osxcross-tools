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

#include "common/formats/compress/lzbitmap.h"

#include <algorithm>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

bool decode(const Bytes &input, size_t capacity, Bytes &output,
            std::string &error) {
  // A vector of exactly the capacity, so that ASan sees a write beyond it.
  output.assign(capacity, 0);
  size_t size = 0;
  const bool ok = compress::decodeLzbitmap(input.data(), input.size(),
                                           output.data(), output.size(), size,
                                           error);
  CHECK(size <= capacity);
  output.resize(std::min(size, capacity));
  return ok;
}

} // unnamed namespace

// The cases are written by scripts/fixtures/lzbitmap.py: streams of Apple's
// libcompression with the data that they were made from, and hand-made ones
// whose output is what applying their groups gives.
TEST("lzbitmap decodes Apple's streams and hand-made ones") {
  size_t apple = 0, built = 0, bad = 0;

  for (const harness::Case &entry : harness::loadCases("lzbitmap")) {
    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    const size_t capacity = entry.ok ? entry.expected.size() : 1u << 17;
    const bool ok = decode(entry.input, capacity, output, error);
    CHECK_EQ(ok, entry.ok);

    if (entry.ok) {
      CHECK(output == entry.expected);
      (entry.name.compare(0, 6, "apple-") == 0 ? apple : built)++;
    } else {
      CHECK(!error.empty());
      bad++;
    }
  }

  CHECK(apple > 20);
  CHECK(built > 190);
  CHECK(bad >= 30);
}

TEST("lzbitmap stops at a buffer that is too small") {
  for (const harness::Case &entry : harness::loadCases("lzbitmap")) {
    if (!entry.ok || entry.expected.empty())
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    CHECK(!decode(entry.input, entry.expected.size() - 1, output, error));
    CHECK_CONTAINS(error, "too large");
    // What was counted before the failure is the start of the output.
    CHECK(std::equal(output.begin(), output.end(), entry.expected.begin()));
  }
}

TEST("lzbitmap: a stream that is cut off fails at every length") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("lzbitmap")) {
    // Bytes after the end chunk are ignored, so junk is left out.
    if (!entry.ok || entry.input.size() > 700 ||
        entry.name == "junk-after-end")
      continue;

    ut::Context context(entry.name);

    for (size_t length = 0; length < entry.input.size(); length++) {
      const Bytes cut(entry.input.begin(), entry.input.begin() + length);
      Bytes output;
      std::string error;
      CHECK(!decode(cut, entry.expected.size(), output, error));
      CHECK(!error.empty());
      checked++;
    }
  }

  CHECK(checked > 1000);
}

TEST("lzbitmap survives every single changed byte") {
  for (const harness::Case &entry : harness::loadCases("lzbitmap")) {
    if (!entry.ok || entry.input.size() > 700)
      continue;

    ut::Context context(entry.name);

    for (size_t at = 0; at < entry.input.size(); at++) {
      for (int flip : {1, 0x80, 0xff}) {
        Bytes damaged = entry.input;
        damaged[at] ^= static_cast<uint8_t>(flip);
        Bytes output;
        std::string error;
        // Some changes give other data; none may leave the buffers.
        if (!decode(damaged, entry.expected.size(), output, error))
          CHECK(!error.empty());
      }
    }
  }
}
