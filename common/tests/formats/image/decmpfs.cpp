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

#include "common/formats/image/decmpfs.h"

#include <algorithm>
#include <cstring>

#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

namespace {

void putLE(Bytes &out, uint64_t value, size_t width) {
  for (size_t i = 0; i < width; i++)
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

Bytes attribute(uint32_t type, uint64_t size, const Bytes &payload) {
  Bytes out = {'f', 'p', 'm', 'c'};
  putLE(out, type, 4);
  putLE(out, size, 8);
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

Bytes content(size_t size) {
  Bytes out(size);

  for (size_t i = 0; i < size; i++)
    out[i] = static_cast<uint8_t>(i * 7 + i / 251);

  return out;
}

image::ForkRead reader(const Bytes &fork) {
  return [&fork](uint64_t offset, uint8_t *buffer, size_t size,
                 std::string &error) {
    if (offset > fork.size() || size > fork.size() - offset) {
      error = "short fork";
      return false;
    }

    if (size != 0)
      memcpy(buffer, fork.data() + offset, size);

    return true;
  };
}

// A fork of type 8: the offsets of the blocks, and the blocks, here all
// stored (after 0x06).
Bytes storedChunks(const Bytes &data) {
  const size_t count = (data.size() + 65535) / 65536;
  Bytes table, blocks;
  uint32_t offset = static_cast<uint32_t>(4 * (count + 1));

  for (size_t i = 0; i < count; i++) {
    const size_t part = std::min<size_t>(65536, data.size() - i * 65536);
    putLE(table, offset, 4);
    blocks.push_back(0x06);
    blocks.insert(blocks.end(), data.begin() + i * 65536,
                  data.begin() + i * 65536 + part);
    offset += static_cast<uint32_t>(part + 1);
  }

  putLE(table, offset, 4);
  table.insert(table.end(), blocks.begin(), blocks.end());
  return table;
}

bool readAll(const image::VolumeEntry &entry, const Bytes &fork, size_t piece,
             Bytes &out, std::string &error) {
  out.assign(static_cast<size_t>(entry.size), 0);

  for (size_t pos = 0; pos < out.size(); pos += piece) {
    const size_t part = std::min(piece, out.size() - pos);

    if (!image::readDecmpfs(entry, reader(fork), pos, out.data() + pos, part,
                            error))
      return false;
  }

  return true;
}

} // unnamed namespace

TEST("decmpfs takes type and size from the attribute") {
  std::string error;
  image::VolumeEntry entry;
  REQUIRE(image::parseDecmpfs(attribute(3, 4, {0xff, 1, 2, 3, 4}), entry,
                              error));
  CHECK_EQ(entry.storage, image::VolumeEntry::COMPRESSED_ATTR);
  CHECK_EQ(entry.compression, 3u);
  CHECK_EQ(entry.size, 4u);
  CHECK(entry.inlineData == Bytes({0xff, 1, 2, 3, 4}));

  image::VolumeEntry fork;
  REQUIRE(image::parseDecmpfs(attribute(8, 100000, Bytes()), fork, error));
  CHECK_EQ(fork.storage, image::VolumeEntry::COMPRESSED_RSRC);
  CHECK(fork.inlineData.empty());

  image::VolumeEntry other;
  REQUIRE(image::parseDecmpfs(attribute(14, 5, Bytes()), other, error));
  CHECK_EQ(other.storage, image::VolumeEntry::UNSUPPORTED);
  CHECK_EQ(other.compression, 14u);
  CHECK_EQ(other.size, 5u);
}

TEST("decmpfs leaves the size without a decmpfs attribute") {
  std::string error;

  for (const Bytes &value :
       {Bytes(), Bytes(15, 0), Bytes({'x', 'p', 'm', 'c', 3, 0, 0, 0, 1, 0, 0,
                                      0, 0, 0, 0, 0})}) {
    image::VolumeEntry entry;
    entry.size = 77;
    REQUIRE(image::parseDecmpfs(value, entry, error));
    CHECK_EQ(entry.storage, image::VolumeEntry::UNSUPPORTED);
    CHECK_EQ(entry.compression, 0u);
    CHECK_EQ(entry.size, 77u);
    uint8_t byte;
    CHECK(!image::readDecmpfs(entry, reader(value), 0, &byte, 1, error));
    CHECK_EQ(error, "a compressed file without its decmpfs attribute");
  }
}

TEST("decmpfs refuses an implausible size of inline data") {
  std::string error;
  image::VolumeEntry entry;
  CHECK(!image::parseDecmpfs(attribute(7, 1ull << 40, Bytes()), entry, error));
  CHECK_CONTAINS(error, "implausible");
}

TEST("decmpfs reads stored data in the attribute") {
  std::string error;
  image::VolumeEntry entry;
  REQUIRE(image::parseDecmpfs(attribute(3, 4, {0xff, 1, 2, 3, 4}), entry,
                              error));
  uint8_t out[2];
  REQUIRE(image::readDecmpfs(entry, reader(Bytes()), 1, out, 2, error));
  CHECK_EQ(out[0], 2);
  CHECK_EQ(out[1], 3);
}

TEST("decmpfs reads stored data of type 9 after 0xcc") {
  std::string error;
  image::VolumeEntry entry;
  REQUIRE(image::parseDecmpfs(attribute(9, 3, {0xcc, 1, 2, 3}), entry,
                              error));
  CHECK_EQ(entry.storage, image::VolumeEntry::COMPRESSED_ATTR);
  uint8_t out[3];
  REQUIRE(image::readDecmpfs(entry, reader(Bytes()), 0, out, 3, error));
  CHECK(Bytes(out, out + 3) == Bytes({1, 2, 3}));

  // Another first byte, too few and too many bytes.
  for (const Bytes &payload :
       {Bytes({0xff, 1, 2, 3}), Bytes({0xcc, 1, 2}),
        Bytes({0xcc, 1, 2, 3, 4}), Bytes()}) {
    REQUIRE(image::parseDecmpfs(attribute(9, 3, payload), entry, error));
    CHECK(!image::readDecmpfs(entry, reader(Bytes()), 0, out, 3, error));
  }
}

TEST("decmpfs reads type 10 blocks after 0xcc") {
  const Bytes data = content(70000);
  Bytes fork = storedChunks(data);
  std::string error;
  image::VolumeEntry entry;
  REQUIRE(image::parseDecmpfs(attribute(10, data.size(), Bytes()), entry,
                              error));
  CHECK_EQ(entry.storage, image::VolumeEntry::COMPRESSED_RSRC);
  entry.rsrcSize = fork.size();
  Bytes out;
  // The blocks of storedChunks() have 0x06.
  CHECK(!readAll(entry, fork, 100000, out, error));

  fork[12] = 0xcc;
  fork[12 + 65537] = 0xcc;
  REQUIRE(readAll(entry, fork, 100000, out, error));
  CHECK(out == data);
}

TEST("decmpfs reads a resource fork through the given function") {
  const Bytes data = content(150000);
  const Bytes fork = storedChunks(data);
  std::string error;
  image::VolumeEntry entry;
  REQUIRE(image::parseDecmpfs(attribute(8, data.size(), Bytes()), entry,
                              error));
  entry.rsrcSize = fork.size();
  Bytes out;

  for (size_t piece : {size_t(1), size_t(4097), size_t(65537),
                       size_t(200000)}) {
    if (piece == 1) {
      // Single bytes at the ends of the blocks only.
      for (size_t at : {size_t(0), size_t(65535), size_t(65536),
                        size_t(131072), size_t(149999)}) {
        uint8_t byte;
        REQUIRE(image::readDecmpfs(entry, reader(fork), at, &byte, 1, error));
        CHECK_EQ(byte, data[at]);
      }

      continue;
    }

    REQUIRE(readAll(entry, fork, piece, out, error));
    CHECK(out == data);
  }

  Bytes cut(fork.begin(), fork.begin() + 100);
  entry.rsrcSize = cut.size();
  CHECK(!readAll(entry, cut, 1000, out, error));
}
