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

#include "compress/inflate.h"

#include <algorithm>

#include "harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

compress::Inflater::Format formatOf(const std::string &name) {
  return name == "zlib" ? compress::Inflater::ZLIB : compress::Inflater::RAW;
}

// Decodes with input pieces of 'inChunk' bytes and output buffers of
// 'outChunk' bytes, as a caller of the streaming interface does: the input
// that was not used stays in 'held' and is passed again. Returns false on
// failure (or if the input ends early). 'used' is the number of input bytes
// that the data took.
bool inflatePieces(compress::Inflater::Format format, const Bytes &input,
                   size_t inChunk, size_t outChunk, Bytes &output,
                   size_t *used = nullptr) {
  compress::Inflater inflater(format);
  Bytes buffer(outChunk);
  Bytes held;
  size_t pos = 0;
  bool wantInput = true;
  output.clear();

  for (;;) {
    if (wantInput) {
      size_t take = std::min(inChunk, input.size() - pos);
      held.insert(held.end(), input.begin() + pos, input.begin() + pos + take);
      pos += take;
    }

    size_t inSize = held.size();
    size_t outSize = outChunk;
    compress::Inflater::Status status =
        inflater.inflate(held.data(), inSize, buffer.data(), outSize);
    held.erase(held.begin(), held.begin() + inSize);
    output.insert(output.end(), buffer.begin(), buffer.begin() + outSize);

    if (status == compress::Inflater::DONE) {
      if (used)
        *used = pos - held.size();

      return true;
    }

    if (status == compress::Inflater::FAILED)
      return false;

    wantInput = status == compress::Inflater::NEED_INPUT;

    if (wantInput && pos == input.size())
      return false;
  }
}

Bytes bytes(const std::string &text) { return Bytes(text.begin(), text.end()); }

} // unnamed namespace

// The cases are written by scripts/gen-fixtures.py. The expected output is
// that of Python's zlib; for the encoder in the script, it is the list of
// symbols that it was given (and zlib agrees). "damaged-" cases are good
// streams with one change, where zlib decides if it is still valid.
TEST("inflate agrees with zlib on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("inflate");
  size_t failures = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    bool ok = compress::inflateAll(formatOf(entry.format), entry.input.data(),
                                   entry.input.size(), output, 1 << 24, error);

    // A zlib stream that is valid and has more data after it is accepted
    // by zlib's decompressobj; so is ours.
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok)
      CHECK(output == entry.expected);

    if (!ok)
      CHECK(!error.empty());

    if (ok != entry.ok)
      failures++;
  }

  CHECK_EQ(failures, 0u);
}

TEST("inflate gives the same result for any piece sizes") {
  std::vector<harness::Case> cases = harness::loadCases("inflate");
  const size_t sizes[][2] = {{1, 1}, {1, 4096}, {3, 7}, {64, 1}, {4096, 33},
                             {100000, 1000}, {7, 100000}};
  size_t checked = 0;

  for (size_t i = 0; i < cases.size(); i++) {
    const harness::Case &entry = cases[i];

    // The big cases only with the larger pieces, or it takes too long.
    bool big = entry.expected.size() > 70000 || entry.input.size() > 70000;

    if (big && i % 5 != 0)
      continue;

    for (const auto &size : sizes) {
      if (big && (size[0] < 3 || size[1] < 33))
        continue;

      ut::Context context(entry.name + " " + std::to_string(size[0]) + "/" +
                          std::to_string(size[1]));
      Bytes output;
      bool ok = inflatePieces(formatOf(entry.format), entry.input, size[0],
                              size[1], output);
      CHECK_EQ(ok, entry.ok);

      if (ok && entry.ok)
        CHECK(output == entry.expected);

      checked++;
    }
  }

  CHECK(checked > 1000);
}

TEST("inflate stops at the end of the data and reports the input used") {
  std::vector<harness::Case> cases = harness::loadCases("inflate");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.name.find("damaged") == 0 ||
        entry.input.size() > 5000)
      continue;

    ut::Context context(entry.name);
    Bytes padded = entry.input;
    const char *tail = "TAIL-AFTER-THE-STREAM";
    padded.insert(padded.end(), tail, tail + 21);
    Bytes output;
    std::string error;
    size_t used = 0;
    REQUIRE(compress::inflateAll(formatOf(entry.format), padded.data(),
                                 padded.size(), output, 1 << 24, error,
                                 &used));
    CHECK(output == entry.expected);
    CHECK_EQ(used, entry.input.size());

    // The same in pieces, where the tail arrives with the end.
    Bytes pieces;
    size_t usedPieces = 0;
    REQUIRE(inflatePieces(formatOf(entry.format), padded, 5, 19, pieces,
                          &usedPieces));
    CHECK_EQ(usedPieces, entry.input.size());
    checked++;
  }

  CHECK(checked > 50);
}

TEST("inflate of hand made streams") {
  Bytes output;
  std::string error;

  // "hello" in a stored block: BFINAL=1, BTYPE=00, LEN 5, NLEN ~5.
  const uint8_t stored[] = {0x01, 0x05, 0x00, 0xfa, 0xff,
                            'h',  'e',  'l',  'l',  'o'};
  REQUIRE(compress::inflateAll(compress::Inflater::RAW, stored, sizeof(stored),
                               output, 100, error));
  CHECK(output == bytes("hello"));

  // "hello" with the fixed code, as zlib writes it.
  const uint8_t fixed[] = {0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x07, 0x00};
  REQUIRE(compress::inflateAll(compress::Inflater::RAW, fixed, sizeof(fixed),
                               output, 100, error));
  CHECK(output == bytes("hello"));

  // The same as a zlib stream, with the Adler-32 of "hello" (062c0215).
  const uint8_t zlibStream[] = {0x78, 0x9c, 0xcb, 0x48, 0xcd, 0xc9, 0xc9,
                                0x07, 0x00, 0x06, 0x2c, 0x02, 0x15};
  REQUIRE(compress::inflateAll(compress::Inflater::ZLIB, zlibStream,
                               sizeof(zlibStream), output, 100, error));
  CHECK(output == bytes("hello"));

  // A wrong Adler-32.
  Bytes bad(zlibStream, zlibStream + sizeof(zlibStream));
  bad[12] ^= 1;
  CHECK(!compress::inflateAll(compress::Inflater::ZLIB, bad.data(),
                              bad.size(), output, 100, error));
  CHECK_CONTAINS(error, "checksum");
  CHECK(output.empty());

  // The data is too large for the limit.
  CHECK(!compress::inflateAll(compress::Inflater::RAW, fixed, sizeof(fixed),
                              output, 4, error));
  CHECK_CONTAINS(error, "too large");

  // Truncated at every length.
  for (size_t size = 0; size < sizeof(zlibStream); size++) {
    ut::Context context("truncated to " + std::to_string(size));
    CHECK(!compress::inflateAll(compress::Inflater::ZLIB, zlibStream, size,
                                output, 100, error));
  }
}

TEST("inflate rejects invalid zlib headers") {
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

    const uint8_t data[] = {row.cmf, flg, 0x03, 0x00, 0, 0, 0, 1};
    Bytes output;
    std::string error;
    CHECK(!compress::inflateAll(compress::Inflater::ZLIB, data, sizeof(data),
                                output, 100, error));
    CHECK_CONTAINS(error, row.message);
  }
}

TEST("inflate rejects invalid blocks") {
  struct Row {
    const char *name;
    Bytes data;
    const char *message;
  };
  const Row rows[] = {
      {"block type 3", {0x07}, "block type"},
      {"stored length check", {0x01, 0x05, 0x00, 0xfa, 0xfe, 'h'},
       "stored block length"},
      // Fixed blocks, written with fixtures/inflate.py: the length symbol
      // 286, a match of 3 bytes with distance 2 after one byte, and the
      // distance symbol 30. zlib refuses all three.
      {"length symbol 286", {0x1b, 0x03, 0x00}, "symbol"},
      {"distance before the start", {0x4b, 0x04, 0x42, 0x00}, "too far back"},
      {"distance symbol 30", {0x4b, 0x04, 0x3e, 0x00}, "distance symbol"},
  };

  for (const Row &row : rows) {
    ut::Context context(row.name);
    Bytes output;
    std::string error;
    CHECK(!compress::inflateAll(compress::Inflater::RAW, row.data.data(),
                                row.data.size(), output, 100, error));
    CHECK_CONTAINS(error, row.message);
  }
}

TEST("inflate reports NEED_OUTPUT and the total") {
  const uint8_t stored[] = {0x01, 0x05, 0x00, 0xfa, 0xff,
                            'h',  'e',  'l',  'l',  'o'};
  compress::Inflater inflater(compress::Inflater::RAW);
  uint8_t out[3];
  size_t inSize = sizeof(stored);
  size_t outSize = sizeof(out);
  CHECK_EQ(inflater.inflate(stored, inSize, out, outSize),
           compress::Inflater::NEED_OUTPUT);
  CHECK_EQ(outSize, 3u);
  CHECK_EQ(inSize, sizeof(stored));
  CHECK_EQ(inflater.totalOut(), 5u);

  // Everything was used; the 2 bytes that are left are in the window.
  inSize = 0;
  outSize = sizeof(out);
  CHECK_EQ(inflater.inflate(stored, inSize, out, outSize),
           compress::Inflater::DONE);
  CHECK_EQ(outSize, 2u);
  CHECK_EQ(std::string(reinterpret_cast<char *>(out), 2), "lo");
}
