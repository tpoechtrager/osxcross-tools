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

#include "common/formats/compress/lzfse.h"

#include <algorithm>

#include "common/formats/compress/lzvn.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

bool decode(const Bytes &input, size_t capacity, Bytes &output,
            std::string &error) {
  output.assign(capacity, 0);
  size_t size = 0;
  const bool ok = compress::decodeLzfse(input.data(), input.size(),
                                        output.data(), output.size(), size,
                                        error);
  CHECK(size <= capacity);
  output.resize(std::min(size, capacity));
  return ok;
}

Bytes sampleData(size_t size, unsigned seed) {
  Bytes data(size);
  uint32_t state = seed * 2654435761u + 1;

  for (size_t i = 0; i < size; i++) {
    state = state * 1103515245u + 12345u;
    data[i] = static_cast<uint8_t>((state >> 16) % 7 == 0 ? (state >> 8)
                                                          : 'a' + (i / 13) % 5);
  }

  return data;
}

} // unnamed namespace

TEST("without the LZFSE library the functions say how to get it") {
  if (compress::lzfseAvailable())
    SKIP("built with LZFSE=1");

  Bytes output;
  std::string error;
  const Bytes end = {'b', 'v', 'x', '$'};
  CHECK(!decode(end, 10, output, error));
  CHECK_CONTAINS(error, "LZFSE=1");
  CHECK_CONTAINS(compress::lzfseUnavailableReason(), "LZFSE=1");
  CHECK(!compress::encodeLzfse(end.data(), end.size(), output, error));
  CHECK_CONTAINS(error, "LZFSE=1");
}

// The cases are written by scripts/fixtures/lzfse.py: stored blocks, blocks
// of LZVN data, and damaged buffers.
TEST("lzfse decodes the hand written buffers") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  size_t good = 0, bad = 0;

  for (const harness::Case &entry : harness::loadCases("lzfse")) {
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

  CHECK(good >= 7);
  CHECK(bad >= 7);
}

TEST("lzfse: a buffer that is too small is an error, an exact one needs a "
     "byte of room") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  const Bytes data = sampleData(5000, 1);
  Bytes packed;
  std::string error;
  REQUIRE(compress::encodeLzfse(data.data(), data.size(), packed, error));
  Bytes output;
  REQUIRE(decode(packed, data.size() + 1, output, error));
  CHECK(output == data);
  CHECK(!decode(packed, data.size(), output, error));
  CHECK_CONTAINS(error, "too large");
  CHECK(!decode(packed, data.size() / 2, output, error));
}

TEST("lzfse round trips data of many sizes and kinds through the library") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  // Sizes below 4 KiB use LZVN, larger text uses LZFSE blocks, noise is
  // stored.
  for (size_t size : {size_t(0), size_t(1), size_t(7), size_t(100),
                      size_t(4095), size_t(4096), size_t(70000),
                      size_t(1) << 20}) {
    for (int kind = 0; kind < 3; kind++) {
      ut::Context context("size " + std::to_string(size) + ", kind " +
                          std::to_string(kind));
      Bytes data = sampleData(size, static_cast<unsigned>(size));

      if (kind == 1) {
        uint32_t state = 99;

        for (uint8_t &byte : data) {
          state = state * 1664525u + 1013904223u;
          byte = static_cast<uint8_t>(state >> 24);
        }
      } else if (kind == 2) {
        std::fill(data.begin(), data.end(), 'z');
      }

      Bytes packed, output;
      std::string error;
      REQUIRE(compress::encodeLzfse(data.data(), data.size(), packed, error));
      REQUIRE(decode(packed, data.size() + 1, output, error));
      CHECK(output == data);
    }
  }
}

TEST("lzfse: every cut of a short stream fails") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  for (size_t size : {size_t(50), size_t(5000)}) {
    const Bytes data = sampleData(size, 5);
    Bytes packed;
    std::string error;
    REQUIRE(compress::encodeLzfse(data.data(), data.size(), packed, error));

    for (size_t length = 0; length < packed.size(); length++) {
      ut::Context context("size " + std::to_string(size) + ", cut to " +
                          std::to_string(length));
      const Bytes cut(packed.begin(), packed.begin() + length);
      Bytes output;
      CHECK(!decode(cut, size + 1, output, error));
      CHECK(!error.empty());
    }
  }
}

// The blocks "bvxn" are decoded by the library with its own LZVN decoder.
// Wrapped like that, every LZVN stream of the tests of lzvn.cpp gives the
// same bytes with the library and with decodeLzvn(), which is written
// apart from it.
TEST("lzvn and the LZVN blocks of the LZFSE library give the same bytes") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  size_t same = 0;

  for (const harness::Case &entry : harness::loadCases("lzvn")) {
    if (!entry.ok || entry.expected.empty() || entry.name == "junk-after-end")
      continue;

    ut::Context context(entry.name);
    Bytes block = {'b', 'v', 'x', 'n'};
    const uint32_t raw = static_cast<uint32_t>(entry.expected.size());
    const uint32_t stored = static_cast<uint32_t>(entry.input.size());

    for (int i = 0; i < 4; i++)
      block.push_back(static_cast<uint8_t>(raw >> (8 * i)));

    for (int i = 0; i < 4; i++)
      block.push_back(static_cast<uint8_t>(stored >> (8 * i)));

    block.insert(block.end(), entry.input.begin(), entry.input.end());
    block.insert(block.end(), {'b', 'v', 'x', '$'});
    Bytes output;
    std::string error;
    REQUIRE(decode(block, entry.expected.size() + 1, output, error));
    CHECK(output == entry.expected);
    same++;
  }

  CHECK(same > 250);
}
