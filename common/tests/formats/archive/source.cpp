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

#include "common/formats/archive/source.h"

#include "test-framework/test.h"

namespace {

std::vector<uint8_t> numbers(size_t count) {
  std::vector<uint8_t> bytes(count);

  for (size_t i = 0; i < count; i++)
    bytes[i] = static_cast<uint8_t>(i);

  return bytes;
}

} // unnamed namespace

TEST("a memory source reads inside its range and refuses the rest") {
  std::vector<uint8_t> bytes = numbers(100);
  archive::MemorySource source(bytes);
  CHECK_EQ(source.size(), 100u);

  uint8_t buffer[10];
  std::string error;
  REQUIRE(source.read(0, buffer, 10, error));
  CHECK_EQ(buffer[9], 9);
  REQUIRE(source.read(90, buffer, 10, error));
  CHECK_EQ(buffer[0], 90);
  REQUIRE(source.read(100, buffer, 0, error));
  CHECK(!source.read(91, buffer, 10, error));
  CHECK(!error.empty());
  CHECK(!source.read(101, buffer, 0, error));
  CHECK(!source.read(UINT64_MAX, buffer, 1, error));
  CHECK(!source.read(1, buffer, SIZE_MAX, error));
}

TEST("a buffer source keeps its bytes and refuses what is outside") {
  const archive::BufferSource source(numbers(100));
  CHECK_EQ(source.size(), 100u);

  uint8_t buffer[10];
  std::string error;
  REQUIRE(source.read(90, buffer, 10, error));
  CHECK_EQ(buffer[0], 90);
  CHECK(!source.read(91, buffer, 10, error));
  CHECK(!error.empty());
  CHECK(!source.read(UINT64_MAX, buffer, 1, error));
}

TEST("a slice reads a window of its base") {
  std::vector<uint8_t> bytes = numbers(100);
  archive::MemorySource base(bytes);
  archive::SliceSource slice(base, 20, 30);
  CHECK_EQ(slice.size(), 30u);

  uint8_t buffer[30];
  std::string error;
  REQUIRE(slice.read(0, buffer, 30, error));
  CHECK_EQ(buffer[0], 20);
  CHECK_EQ(buffer[29], 49);
  REQUIRE(slice.read(29, buffer, 1, error));
  CHECK_EQ(buffer[0], 49);
  CHECK(!slice.read(1, buffer, 30, error));
  CHECK(!slice.read(31, buffer, 0, error));

  // A slice of a slice.
  archive::SliceSource inner(slice, 5, 10);
  REQUIRE(inner.read(0, buffer, 10, error));
  CHECK_EQ(buffer[0], 25);
  CHECK(!inner.read(0, buffer, 11, error));
}

TEST("a slice outside of its base fails every read") {
  std::vector<uint8_t> bytes = numbers(10);
  archive::MemorySource base(bytes);
  uint8_t buffer[1];
  std::string error;

  archive::SliceSource past(base, 5, 6);
  CHECK(!past.read(0, buffer, 1, error));
  archive::SliceSource far(base, 11, 0);
  CHECK(!far.read(0, buffer, 0, error));
  archive::SliceSource huge(base, 1, UINT64_MAX);
  CHECK(!huge.read(0, buffer, 1, error));
  archive::SliceSource wrap(base, UINT64_MAX, 2);
  CHECK(!wrap.read(0, buffer, 1, error));
  archive::SliceSource end(base, 10, 0);
  CHECK(end.read(0, buffer, 0, error));
}
