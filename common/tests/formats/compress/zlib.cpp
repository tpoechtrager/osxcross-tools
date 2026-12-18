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


#include "common/formats/compress/zlib.h"

#include <algorithm>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes bytes(const std::string &text) { return Bytes(text.begin(), text.end()); }

compress::ZlibResult decode(const Bytes &input, size_t capacity,
                            Bytes &output, std::string &error) {
  output.assign(capacity, 0);
  size_t size = 0;
  compress::ZlibResult result = compress::decodeZlib(
      input.data(), input.size(), output.data(), output.size(), size, error);
  output.resize(size);
  return result;
}

// "hello" as a zlib stream, with the Adler-32 of "hello" (062c0215).
const uint8_t Hello[] = {0x78, 0x9c, 0xcb, 0x48, 0xcd, 0xc9, 0xc9,
                         0x07, 0x00, 0x06, 0x2c, 0x02, 0x15};

} // unnamed namespace

// The cases are written by scripts/gen-fixtures.py. The expected output is
// that of Python's zlib. "damaged-" cases are good streams with one change,
// where zlib decides if it is still valid. The raw deflate cases of the same
// directory are not used: the tool decodes only zlib streams.
TEST("zlib agrees with Python's zlib on the fixtures") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib")
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    compress::ZlibResult result =
        decode(entry.input, entry.expected.size() + 1, output, error);
    CHECK_EQ(result == compress::ZLIB_OK, entry.ok);

    if (entry.ok)
      CHECK(output == entry.expected);
    else
      CHECK(!error.empty());

    checked++;
  }

  CHECK(checked > 50);
}

TEST("zlib ignores the bytes after the stream") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib" || !entry.ok ||
        entry.name.find("damaged") == 0 || entry.input.size() > 5000)
      continue;

    ut::Context context(entry.name);
    Bytes padded = entry.input;
    const char *tail = "TAIL-AFTER-THE-STREAM";
    padded.insert(padded.end(), tail, tail + 21);
    Bytes output;
    std::string error;
    REQUIRE(decode(padded, entry.expected.size(), output, error) ==
            compress::ZLIB_OK);
    CHECK(output == entry.expected);
    checked++;
  }

  CHECK(checked > 20);
}

TEST("zlib of a hand made stream, and the reasons for its failures") {
  Bytes good(Hello, Hello + sizeof(Hello));
  Bytes output;
  std::string error;
  REQUIRE(decode(good, 5, output, error) == compress::ZLIB_OK);
  CHECK(output == bytes("hello"));

  // The output buffer is one byte too small.
  CHECK(decode(good, 4, output, error) == compress::ZLIB_TOO_LARGE);
  CHECK_CONTAINS(error, "too large");

  // A wrong Adler-32.
  Bytes bad = good;
  bad[12] ^= 1;
  CHECK(decode(bad, 100, output, error) == compress::ZLIB_FAILED);
  CHECK_CONTAINS(error, "checksum");

  // Corrupt data: a block of type 3.
  bad = good;
  bad[2] = 0x07;
  CHECK(decode(bad, 100, output, error) == compress::ZLIB_FAILED);
  CHECK_CONTAINS(error, "corrupt");

  // Truncated at every length: the error is never empty.
  for (size_t size = 0; size < good.size(); size++) {
    ut::Context context("truncated to " + std::to_string(size));
    Bytes cut(good.begin(), good.begin() + size);
    CHECK(decode(cut, 100, output, error) != compress::ZLIB_OK);
    CHECK(!error.empty());
  }

  // Nothing at all, with an output buffer of no size.
  size_t size = 0;
  CHECK(compress::decodeZlib(nullptr, 0, nullptr, 0, size, error) ==
        compress::ZLIB_FAILED);
}

TEST("zlib rejects invalid headers") {
  struct Row {
    const char *name;
    uint8_t cmf;
    uint8_t flg;
    const char *message;
  };
  const Row rows[] = {
      {"compression method 9", 0x79, 0x9c - 0x01, "method"},
      {"window of 64 KiB", 0x88, 0x00, "method"},
      {"check bits", 0x78, 0x9d, "header"},
      {"preset dictionary", 0x78, 0xbb, "dictionary"},
  };

  for (const Row &row : rows) {
    ut::Context context(row.name);
    uint8_t flg = row.flg;

    // Fix the check bits where the row is about something else.
    if (std::string(row.message) != "header")
      flg = static_cast<uint8_t>(flg + (31 - ((row.cmf << 8 | flg) % 31)) % 31);

    const Bytes data = {row.cmf, flg, 0x03, 0x00, 0, 0, 0, 1};
    Bytes output;
    std::string error;
    CHECK(decode(data, 100, output, error) == compress::ZLIB_FAILED);
    CHECK_CONTAINS(error, row.message);
  }
}

// Every cut and every changed byte of the small fixtures: no failure without
// a reason, and no success with other data than the original (the Adler-32
// catches all of the changes in these sizes, except in the check bits of the
// header, which still decode to the same data).
TEST("zlib: every prefix fails and a changed byte is found or harmless") {
  const uint8_t changes[] = {0x01, 0x10, 0x80, 0xff};
  size_t tried = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib" || !entry.ok || entry.expected.empty() ||
        entry.input.size() > 300)
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;

    for (size_t length = 0; length < entry.input.size(); length++) {
      Bytes cut(entry.input.begin(), entry.input.begin() + length);
      // libdeflate can run past the end of cut-off data and then report
      // too much output.
      CHECK(decode(cut, entry.expected.size() + 1, output, error) !=
            compress::ZLIB_OK);
      CHECK(!error.empty());
      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : changes) {
        Bytes input = entry.input;
        input[i] ^= change;

        if (decode(input, entry.expected.size() + 1, output, error) ==
            compress::ZLIB_OK)
          CHECK(output == entry.expected);
        else
          CHECK(!error.empty());

        tried++;
      }
    }
  }

  CHECK(tried > 1000);
}
