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
#include <cstring>

#include "common/formats/image/partitions.h"
#include "test-framework/test.h"

// GPT and MBR tables written by hand here, with the cases that sfdisk does
// not write: names with characters of every length in UTF-8 and with
// unpaired surrogates, and entries that are empty or outside of the disk.

namespace {

typedef std::vector<uint8_t> Bytes;

void put16(Bytes &b, size_t at, uint32_t v) {
  b[at] = static_cast<uint8_t>(v);
  b[at + 1] = static_cast<uint8_t>(v >> 8);
}

void put32(Bytes &b, size_t at, uint32_t v) {
  put16(b, at, v & 0xffff);
  put16(b, at + 2, v >> 16);
}

void put64(Bytes &b, size_t at, uint64_t v) {
  put32(b, at, static_cast<uint32_t>(v));
  put32(b, at + 4, static_cast<uint32_t>(v >> 32));
}

// A disk of 'sectors' sectors with a GPT whose table is at sector 2.
Bytes gptDisk(size_t sectors, uint32_t count) {
  Bytes disk(sectors * 512, 0);
  disk[510] = 0x55;
  disk[511] = 0xaa;
  memcpy(&disk[512], "EFI PART", 8);
  put64(disk, 512 + 72, 2);
  put32(disk, 512 + 80, count);
  put32(disk, 512 + 84, 128);
  return disk;
}

void setEntry(Bytes &disk, size_t index, uint64_t first, uint64_t last,
              const std::vector<uint16_t> &name) {
  const size_t at = 1024 + index * 128;
  disk[at] = 0xaf; // a type GUID that is not zero
  put64(disk, at + 32, first);
  put64(disk, at + 40, last);

  for (size_t i = 0; i < name.size() && i < 36; i++)
    put16(disk, at + 56 + 2 * i, name[i]);
}

} // unnamed namespace

TEST("a GPT name in UTF-8: one to four bytes and unpaired surrogates") {
  Bytes disk = gptDisk(64, 8);
  setEntry(disk, 0, 10, 19, {'M', 'a', 'c'});
  setEntry(disk, 1, 20, 29, {0x00e9, 0x20ac});            // 2 and 3 bytes
  setEntry(disk, 2, 30, 39, {0xd83d, 0xde00, 'x'});        // U+1F600
  setEntry(disk, 3, 40, 49, {0xd83d, 'y'});                // lone high
  setEntry(disk, 4, 50, 51, {0xde00, 'z'});                // lone low
  setEntry(disk, 5, 52, 53, {0xd83d});                     // high at the end
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  REQUIRE(partitions.size() == 6);
  CHECK_EQ(partitions[0].name, "Mac");
  CHECK_EQ(partitions[1].name, "\xc3\xa9\xe2\x82\xac");
  CHECK_EQ(partitions[2].name, "\xf0\x9f\x98\x80x");
  CHECK_EQ(partitions[3].name, "\xef\xbf\xbd" "y");
  CHECK_EQ(partitions[4].name, "\xef\xbf\xbd" "z");
  CHECK_EQ(partitions[5].name, "\xef\xbf\xbd");
  CHECK_EQ(partitions[0].scheme, "gpt");
  CHECK_EQ(partitions[0].offset, 10u * 512);
  CHECK_EQ(partitions[0].size, 10u * 512);
}

TEST("GPT entries that are empty, reversed or outside of the disk are left "
     "out") {
  Bytes disk = gptDisk(64, 6);
  setEntry(disk, 0, 10, 19, {'a'});
  // The second entry stays empty (all zero).
  setEntry(disk, 2, 30, 20, {'b'});     // the last sector before the first
  setEntry(disk, 3, 100, 110, {'c'});   // beyond the disk
  setEntry(disk, 4, 60, 70, {'d'});     // starts inside, ends beyond
  setEntry(disk, 5, 40, 49, {'e'});
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  REQUIRE(partitions.size() == 2);
  CHECK_EQ(partitions[0].name, "a");
  CHECK_EQ(partitions[1].name, "e");
}

TEST("a GPT header with a table that does not fit gives the whole disk") {
  struct Row {
    const char *what;
    uint32_t count;
    uint32_t entrySize;
    uint64_t tableLba;
  };
  const Row rows[] = {{"no entries", 0, 128, 2},
                      {"too many entries", 100000, 128, 2},
                      {"entries too small", 4, 64, 2},
                      {"entries too large", 4, 5000, 2},
                      {"table beyond the disk", 4, 128, 1000},
                      {"table cut off by the end", 400, 128, 60}};

  for (const Row &row : rows) {
    ut::Context context(row.what);
    Bytes disk = gptDisk(64, row.count);
    put32(disk, 512 + 84, row.entrySize);
    put64(disk, 512 + 72, row.tableLba);
    setEntry(disk, 0, 10, 19, {'a'});
    archive::MemorySource source(disk);
    std::vector<image::Partition> partitions;
    std::string error;
    REQUIRE(image::readPartitions(source, partitions, error));
    REQUIRE(partitions.size() == 1);
    CHECK_EQ(partitions[0].scheme, "none");
    CHECK_EQ(partitions[0].size, disk.size());
  }
}

TEST("an MBR with entries that are empty or outside of the disk") {
  Bytes disk(64 * 512, 0);
  disk[510] = 0x55;
  disk[511] = 0xaa;
  // Entry 0: type 0xaf, sectors 10 to 19. Entry 1: empty. Entry 2: beyond the
  // disk. Entry 3: type 0x07 with 5 sectors at 40.
  disk[446 + 4] = 0xaf;
  put32(disk, 446 + 8, 10);
  put32(disk, 446 + 12, 10);
  disk[446 + 32 + 4] = 0x83;
  put32(disk, 446 + 32 + 8, 1000);
  put32(disk, 446 + 32 + 12, 10);
  disk[446 + 48 + 4] = 0x07;
  put32(disk, 446 + 48 + 8, 40);
  put32(disk, 446 + 48 + 12, 5);
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  REQUIRE(partitions.size() == 2);
  CHECK_EQ(partitions[0].type, "0xaf");
  CHECK_EQ(partitions[0].offset, 10u * 512);
  CHECK_EQ(partitions[1].type, "0x07");
  CHECK_EQ(partitions[1].size, 5u * 512);
}

TEST("an Apple partition map with a block size that the driver map gives") {
  // The driver descriptor map: 'ER', the block size at offset 2.
  Bytes disk(64 * 512 * 4, 0);
  disk[0] = 'E';
  disk[1] = 'R';
  disk[2] = 0x08; // 2048 (big endian 0x0800)
  disk[3] = 0x00;
  const size_t block = 2048;
  disk[block] = 'P';
  disk[block + 1] = 'M';
  put32(disk, block + 4, 0); // overwritten below, big endian
  // Big-endian fields of the map entries.
  auto be32 = [&](size_t at, uint32_t v) {
    disk[at] = static_cast<uint8_t>(v >> 24);
    disk[at + 1] = static_cast<uint8_t>(v >> 16);
    disk[at + 2] = static_cast<uint8_t>(v >> 8);
    disk[at + 3] = static_cast<uint8_t>(v);
  };
  be32(block + 4, 2);   // two entries
  be32(block + 8, 4);   // start (in blocks)
  be32(block + 12, 8);  // size
  memcpy(&disk[block + 16], "volume", 6);
  memcpy(&disk[block + 48], "Apple_HFS", 9);
  const size_t second = 2 * block;
  disk[second] = 'P';
  disk[second + 1] = 'M';
  be32(second + 4, 2);
  be32(second + 8, 20);
  be32(second + 12, 10000); // beyond the disk
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  REQUIRE(partitions.size() == 1);
  CHECK_EQ(partitions[0].scheme, "apm");
  CHECK_EQ(partitions[0].name, "volume");
  CHECK_EQ(partitions[0].type, "Apple_HFS");
  CHECK_EQ(partitions[0].offset, 4u * block);
  CHECK_EQ(partitions[0].size, 8u * block);
}

TEST("an Apple partition map stops at the number of entries, and at a block "
     "without the signature") {
  Bytes disk(64 * 512, 0);
  disk[510] = 0x55;
  disk[511] = 0xaa;
  auto be32 = [&](size_t at, uint32_t v) {
    disk[at] = static_cast<uint8_t>(v >> 24);
    disk[at + 1] = static_cast<uint8_t>(v >> 16);
    disk[at + 2] = static_cast<uint8_t>(v >> 8);
    disk[at + 3] = static_cast<uint8_t>(v);
  };
  // No driver map: the entries start at block 1 of 512 bytes. The first says
  // that there are two; there are four with the signature.
  for (size_t i = 0; i < 4; i++) {
    const size_t at = 512 * (1 + i);
    disk[at] = 'P';
    disk[at + 1] = 'M';
    be32(at + 4, 2);
    be32(at + 8, 10 + 10 * static_cast<uint32_t>(i));
    be32(at + 12, 5);
  }

  {
    archive::MemorySource source(disk);
    std::vector<image::Partition> partitions;
    std::string error;
    REQUIRE(image::readPartitions(source, partitions, error));
    CHECK_EQ(partitions.size(), 2u);
  }

  // The second block has 'P' but not 'M': the map ends there.
  disk[512 * 2 + 1] = 'X';
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  CHECK_EQ(partitions.size(), 1u);
}
