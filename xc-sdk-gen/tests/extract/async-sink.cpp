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

#include "extract/async-sink.h"

#include <cstring>

#include "test-framework/test.h"

namespace {

// A slow target that keeps what it gets.
class Target : public compress::Sink {
public:
  Target() : delayMilliseconds(0), failAfter(SIZE_MAX), calls(0) {}

  bool write(const uint8_t *data, size_t size) override {
    if (delayMilliseconds != 0)
      platform::sleepMilliseconds(delayMilliseconds);

    if (calls++ >= failAfter)
      return false;

    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  std::vector<uint8_t> bytes;
  unsigned delayMilliseconds;
  size_t failAfter;
  size_t calls;
};

} // unnamed namespace

TEST("the bytes come out as they went in") {
  Target target;
  extract::AsyncSink sink(target, 1 << 20);
  REQUIRE(sink.start());
  std::vector<uint8_t> expected;
  uint32_t state = 7;

  // Small and large writes, more than the queue holds.
  for (int i = 0; i < 3000; i++) {
    state = state * 1103515245u + 12345u;
    size_t size = (state >> 16) % (i % 50 == 0 ? 600000 : 700);
    std::vector<uint8_t> piece(size);

    for (size_t j = 0; j < size; j++)
      piece[j] = static_cast<uint8_t>(state >> (j % 24));

    REQUIRE(sink.write(piece.data(), piece.size()));
    expected.insert(expected.end(), piece.begin(), piece.end());
  }

  REQUIRE(sink.close());
  CHECK(target.bytes == expected);
}

TEST("a full queue holds the writer back until the target takes bytes") {
  Target target;
  target.delayMilliseconds = 30;
  extract::AsyncSink sink(target, 400 * 1024);
  REQUIRE(sink.start());
  std::vector<uint8_t> piece(300 * 1024, 7);

  // Each piece is written by the target in 30 ms; the third write has to
  // wait for the first, so that the queue keeps within its size.
  for (int i = 0; i < 4; i++)
    REQUIRE(sink.write(piece.data(), piece.size()));

  REQUIRE(sink.close());
  CHECK_EQ(target.bytes.size(), 4 * piece.size());
}

TEST("a target that fails fails the writer and the close") {
  Target target;
  target.failAfter = 2;
  extract::AsyncSink sink(target, 1 << 20);
  REQUIRE(sink.start());
  std::vector<uint8_t> piece(300 * 1024, 1);
  bool failed = false;

  for (int i = 0; i < 200 && !failed; i++)
    failed = !sink.write(piece.data(), piece.size());

  CHECK(failed);
  CHECK(!sink.close());
}

TEST("abort discards the queue and ends the thread") {
  Target target;
  target.delayMilliseconds = 50;
  extract::AsyncSink sink(target, 1 << 20);
  REQUIRE(sink.start());
  std::vector<uint8_t> piece(300 * 1024, 1);
  REQUIRE(sink.write(piece.data(), piece.size()));
  REQUIRE(sink.write(piece.data(), piece.size()));
  sink.abort();
  CHECK(!sink.write(piece.data(), 1));
  CHECK(target.bytes.size() < 2 * piece.size());
}

TEST("small writes are queued together") {
  Target target;
  extract::AsyncSink sink(target, 1 << 20);
  REQUIRE(sink.start());
  uint8_t byte = 1;

  for (int i = 0; i < 10000; i++)
    REQUIRE(sink.write(&byte, 1));

  REQUIRE(sink.close());
  CHECK_EQ(target.bytes.size(), 10000u);
  // The writes of 1 byte were not passed on one by one.
  CHECK(target.calls < 100);
}
