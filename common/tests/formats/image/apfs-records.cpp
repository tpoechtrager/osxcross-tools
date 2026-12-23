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

// The contents of the records of an APFS file system, and reading data with
// hashes.

#include "common/formats/image/apfs/records.h"

#include <cstring>

#include "common/formats/image/apfs/data-hashes.h"
#include "common/formats/image/apfs/file-system.h"
#include "common/tests/harness/apfs-image.h"
#include "test-framework/test.h"

namespace {

using namespace image::apfs;
using image::DataHashes;
using util::Bytes;
namespace built = harness::apfs;

// Each returns the message, or "" if the record is valid.
std::string checkName(const built::Record &record, NameRecord &name,
                      bool hashed = true) {
  std::string error;
  const bool ok =
      parseName(record.key.data(), record.key.size(), record.value.data(),
                record.value.size(), hashed, name, error);
  CHECK_EQ(ok, error.empty());
  return error;
}

std::string checkInode(const built::Record &record, InodeRecord &inode) {
  std::string error;
  const bool ok =
      parseInode(record.key.data(), record.key.size(), record.value.data(),
                 record.value.size(), inode, error);
  CHECK_EQ(ok, error.empty());
  return error;
}

std::string checkAttribute(const built::Record &record,
                           AttributeRecord &attribute) {
  std::string error;
  const bool ok =
      parseAttribute(record.key.data(), record.key.size(), record.value.data(),
                     record.value.size(), attribute, error);
  CHECK_EQ(ok, error.empty());
  return error;
}

Bytes makeData(size_t size) {
  Bytes data(size);

  for (size_t i = 0; i < size; i++)
    data[i] = static_cast<uint8_t>(i * 7 + i / 251);

  return data;
}

} // unnamed namespace

TEST("apfs records: names of directory entries") {
  NameRecord name;
  built::Record record = built::makeName(2, 77, "a:b", 16, 8);
  CHECK_EQ(checkName(record, name), "");
  CHECK_EQ(std::string(name.name, name.nameSize), "a:b");
  CHECK_EQ(name.inode, 16u);
  CHECK_EQ(name.type, 8u);

  // The plain key has the length in 16 bits and no hash.
  built::Record plain = record;
  plain.key.erase(plain.key.begin() + 8, plain.key.begin() + 10);
  plain.key[8] = 4;
  plain.key[9] = 0;
  CHECK_EQ(checkName(plain, name, /*hashed=*/false), "");
  CHECK_EQ(std::string(name.name, name.nameSize), "a:b");
  plain.key[9] = 4;
  CHECK_CONTAINS(checkName(plain, name, /*hashed=*/false), "wrong length");

  // The bits of the type above the lower 4 are reserved.
  record.value[16] |= 0x10;
  CHECK_EQ(checkName(record, name), "");
  CHECK_EQ(name.type, 8u);

  for (const char *bad : {"", ".", "..", "/", "a/b", "/a", "a/"})
    CHECK_CONTAINS(checkName(built::makeName(2, 77, bad, 16, 8), name), "'/'");

  for (const char *good : {"...", ".a", "..a", "\xff"})
    CHECK_EQ(checkName(built::makeName(2, 77, good, 16, 8), name), "");

  record.key.resize(11);
  CHECK_CONTAINS(checkName(record, name), "too short");
  record = built::makeName(2, 77, "a", 16, 8);
  record.value.pop_back();
  CHECK_CONTAINS(checkName(record, name), "wrong size");
}

TEST("apfs records: inodes and their extended fields") {
  InodeRecord inode;
  built::Record record = built::makeInode(16, 2, 0100644, 5000);
  CHECK_EQ(checkInode(record, inode), "");
  CHECK_EQ(inode.parent, 2u);
  CHECK_EQ(inode.stream, 16u);
  CHECK_EQ(inode.modified, 1700000000000000000ll);
  CHECK_EQ(inode.owner, 501u);
  CHECK_EQ(inode.group, 20u);
  CHECK_EQ(inode.mode, 0100644u);
  CHECK(inode.hasStream);
  CHECK_EQ(inode.streamSize, 5000u);
  CHECK(!inode.hasPreviousSize);

  CHECK_EQ(checkInode(built::makeInode(16, 2, 0100644, 0, 77), inode), "");
  CHECK(!inode.hasStream);
  CHECK_EQ(inode.uncompressedSize, 77u);
  CHECK_EQ(inode.bsdFlags, BsdCompressed);
  CHECK_EQ(inode.flags, InodeHasUncompressedSize);

  // A field of 1 byte in front of the stream takes 8 bytes. The fields are at
  // offset 92: their number, the size of their data and the descriptions.
  Bytes &value = record.value;
  const Bytes description = {4, 2, 1, 0};
  value.insert(value.begin() + 96, description.begin(), description.end());
  value.insert(value.begin() + 104, 8, 0);
  value[92] = 2;
  value[94] = 48;
  CHECK_EQ(checkInode(record, inode), "");
  CHECK_EQ(inode.streamSize, 5000u);

  // The previous size is field 5.
  value[96] = 5;
  CHECK_EQ(checkInode(record, inode), "");
  CHECK(inode.hasPreviousSize);

  // The streams of a file cannot be two.
  value[96] = 8;
  CHECK_CONTAINS(checkInode(record, inode), "extended fields");
  value[98] = 40;
  CHECK_CONTAINS(checkInode(record, inode), "extended fields");

  // Every size but the whole is wrong, also with exact copies for
  // AddressSanitizer.
  record = built::makeInode(16, 2, 0100644, 5000);

  for (size_t size = 0; size < record.value.size(); size++) {
    built::Record cut;
    cut.key = record.key;
    cut.value.assign(record.value.begin(), record.value.begin() + size);
    CHECK_EQ(checkInode(cut, inode).empty(), size == 92);
  }

  record.key.push_back(0);
  CHECK_CONTAINS(checkInode(record, inode), "wrong size");
}

TEST("apfs records: attributes") {
  AttributeRecord attribute;
  built::Record record = built::makeAttribute(16, "name", {1, 2, 3});
  CHECK_EQ(checkAttribute(record, attribute), "");
  CHECK_EQ(std::string(attribute.name, attribute.nameSize), "name");
  CHECK(!attribute.isStream);
  CHECK(Bytes(attribute.data, attribute.data + attribute.size) ==
        Bytes({1, 2, 3}));

  // macOS sets 0x10 for some.
  record = built::makeStreamAttribute(16, "name", 99, 5000);
  record.value[0] = 0x11;
  CHECK_EQ(checkAttribute(record, attribute), "");
  CHECK(attribute.isStream);
  CHECK_EQ(attribute.stream, 99u);
  CHECK_EQ(attribute.size, 5000u);

  for (unsigned flags : {0u, 3u, 4u}) {
    record = built::makeAttribute(16, "name", {1}, flags);
    CHECK_CONTAINS(checkAttribute(record, attribute), "neither");
  }

  record = built::makeAttribute(16, "name", Bytes(47), 1);
  CHECK_CONTAINS(checkAttribute(record, attribute), "damaged data stream");
  record = built::makeAttribute(16, "name", {1});
  record.value.push_back(0);
  CHECK_CONTAINS(checkAttribute(record, attribute), "wrong size");
  record = built::makeAttribute(16, std::string("a\0b", 3), {1});
  CHECK_CONTAINS(checkAttribute(record, attribute), "damaged name");
  record = built::makeAttribute(16, "name", {1});
  record.key.pop_back();
  CHECK_CONTAINS(checkAttribute(record, attribute), "damaged name");
}

// Data of 40000 bytes with hashes of 16 KiB: the last one has 7232 bytes and
// what is behind them in the block.
TEST("apfs hashes: every byte that is read is checked, and no other") {
  for (bool stored : {true, false}) {
    ut::Context context(stored ? "stored" : "uncompressed");
    const size_t size = 40000;
    Bytes disk = makeData(40960);

    if (!stored)
      std::fill(disk.begin() + size, disk.end(), 0);

    DataHashes hashes;
    hashes.algorithm = crypto::SHA256;

    for (size_t at = 0; at < disk.size(); at += 16384) {
      const size_t part = std::min<size_t>(16384, disk.size() - at);
      hashes.ranges.push_back(DataHashes::Range{at, part});
      util::append(hashes.digests,
                   crypto::hash(crypto::SHA256, &disk[at], part));
    }

    size_t calls = 0;
    const DataRead read = [&](uint64_t offset, uint8_t *buffer, size_t count,
                              std::string &) {
      // Without stored bytes behind it, nothing is read there.
      REQUIRE(offset + count <= (stored ? disk.size() : size));
      memcpy(buffer, &disk[static_cast<size_t>(offset)], count);
      calls++;
      return true;
    };
    const auto check = [&](size_t offset, size_t count) {
      Bytes buffer(count + 1, 0xee);
      std::string error;

      if (!readHashed(hashes, size, stored, read, offset, buffer.data(), count,
                      error))
        return error;

      CHECK(memcmp(buffer.data(), &disk[offset], count) == 0);
      CHECK_EQ(buffer[count], 0xee);
      return std::string();
    };

    const size_t places[] = {0,     1,     4096,  16383, 16384, 16385,
                             32767, 32768, 32769, 39999, 40000};

    for (size_t from : places) {
      for (size_t to : places) {
        if (from < to)
          CHECK_EQ(check(from, to - from), "");
      }
    }

    // The whole data is read at once, and the bytes behind it.
    calls = 0;
    CHECK_EQ(check(0, size), "");
    CHECK_EQ(calls, stored ? 2u : 1u);

    disk[20000] ^= 1;
    CHECK_EQ(check(0, 16384), "");
    CHECK_EQ(check(32768, 7232), "");
    CHECK_CONTAINS(check(0, 16385), "offset 16384 does not match");
    CHECK_CONTAINS(check(32767, 1), "offset 16384 does not match");
    CHECK_CONTAINS(check(0, size), "offset 16384 does not match");
    disk[20000] ^= 1;

    if (stored) {
      disk[40959] ^= 1;
      CHECK_CONTAINS(check(0, size), "offset 32768 does not match");
      CHECK_EQ(check(0, 32768), "");
      disk[40959] ^= 1;
    }

    // A part without a hash.
    hashes.ranges.erase(hashes.ranges.begin() + 1);
    hashes.digests.erase(hashes.digests.begin() + 32,
                         hashes.digests.begin() + 64);
    CHECK_EQ(check(0, 16384), "");
    CHECK_EQ(check(32768, 1), "");
    CHECK_CONTAINS(check(0, 16385), "offset 16384 has no hash");
    CHECK_CONTAINS(check(32767, 2), "offset 32767 has no hash");
    hashes.ranges.pop_back();
    hashes.digests.resize(32);
    CHECK_CONTAINS(check(32768, 1), "offset 32768 has no hash");
  }
}

TEST("apfs hashes: a failed read is an error") {
  DataHashes hashes;
  hashes.algorithm = crypto::SHA256;
  hashes.ranges.push_back(DataHashes::Range{0, 4096});
  hashes.digests.resize(32);
  uint8_t bytes[4096];
  std::string error;

  for (size_t size : {size_t(100), size_t(4096)}) {
    CHECK(!readHashed(
        hashes, 4096, /*stored=*/true,
        [](uint64_t, uint8_t *, size_t, std::string &reason) {
          reason = "no disk";
          return false;
        },
        0, bytes, size, error));
    CHECK_EQ(error, "no disk");
  }
}

TEST("apfs hashes: the records of a stream and their limit") {
  const Bytes data = makeData(8192);
  built::Image::Options options;
  options.sealed = true;
  options.leafRecords = 2;
  options.records.push_back(built::makeInode(16, 2, 0100644, 20000));

  for (uint64_t offset : {0, 8192, 16384})
    options.records.push_back(built::makeHash(
        16, offset, offset < 16384 ? data : Bytes(data.begin(),
                                                  data.begin() + 4096)));

  // Another kind of information is not a hash.
  built::Record other = built::makeHash(16, 0, data);
  other.key[15] = 2;
  options.records.push_back(other);
  options.records.push_back(built::makeHash(17, 0, data));

  const built::Image image(options);
  archive::MemorySource source(image.data);
  Container container;
  FileSystem files;
  std::string error;
  REQUIRE(container.open(source, error) == OPENED);
  REQUIRE(files.open(container, container.volumes()[0], error) == OPENED);

  DataHashes hashes;
  CHECK(files.findHashes(16, 20000, 3, hashes, error));
  REQUIRE(hashes.ranges.size() == 3);
  CHECK_EQ(hashes.ranges[1].start, 8192u);
  CHECK_EQ(hashes.ranges[1].size, 8192u);
  CHECK_EQ(hashes.ranges[2].size, 4096u);
  CHECK_EQ(hashes.digests.size(), 96u);
  CHECK(Bytes(hashes.digests.begin(), hashes.digests.begin() + 32) ==
        crypto::hash(crypto::SHA256, data));
  CHECK_EQ(files.recordsRead(), 3u);

  CHECK(!files.findHashes(16, 20000, 2, hashes, error));
  CHECK_CONTAINS(error, "too many hashes");
  CHECK(!files.findHashes(16, 16384, 3, hashes, error));
  CHECK_CONTAINS(error, "behind the end");

  // SHA-256 has 32 bytes, whatever the record says.
  options.records[1].value[2] = 31;
  const built::Image wrong(options);
  archive::MemorySource wrongSource(wrong.data);
  Container wrongContainer;
  FileSystem wrongFiles;
  REQUIRE(wrongContainer.open(wrongSource, error) == OPENED);
  REQUIRE(wrongFiles.open(wrongContainer, wrongContainer.volumes()[0], error) ==
          OPENED);
  CHECK(!wrongFiles.findHashes(16, 20000, 3, hashes, error));
  CHECK_CONTAINS(error, "wrong size of a hash");

  // Nothing is not an error, but the data cannot be read.
  CHECK(files.findHashes(18, 100, 3, hashes, error));
  CHECK(hashes.present());
  CHECK(hashes.ranges.empty());
}
