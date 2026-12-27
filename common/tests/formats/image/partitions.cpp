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

#include "common/formats/image/partitions.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

// The format of the expected files: scheme, type, name, offset and size.
std::string listing(const std::vector<image::Partition> &partitions) {
  std::string text;

  for (const image::Partition &partition : partitions) {
    text += partition.scheme + "\t" + partition.type + "\t" + partition.name +
            "\t" + std::to_string(partition.offset) + "\t" +
            std::to_string(partition.size) + "\n";
  }

  return text;
}

} // unnamed namespace

// The disks come from scripts/fixtures/partitions.py: sfdisk writes and lists
// the GPT and MBR cases, a small writer makes the Apple partition maps.
TEST("partitions of GPT, MBR and Apple partition map disks") {
  std::vector<harness::Case> cases = harness::loadCases("partitions");
  CHECK(cases.size() >= 8);

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    std::vector<image::Partition> partitions;
    std::string error;
    REQUIRE(image::readPartitions(source, partitions, error));
    CHECK_EQ(listing(partitions),
             std::string(entry.expected.begin(), entry.expected.end()));
  }
}

TEST("partitions of a disk that cannot be read") {
  class Failing : public archive::Source {
  public:
    uint64_t size() const override { return 1 << 20; }
    bool read(uint64_t, uint8_t *, size_t, std::string &error) const override {
      error = "read failed";
      return false;
    }
  } source;

  std::vector<image::Partition> partitions;
  std::string error;
  CHECK(!image::readPartitions(source, partitions, error));
  CHECK_EQ(error, "read failed");
}

TEST("partitions: a GPT entry whose length would overflow is left out") {
  std::vector<uint8_t> disk(64 * 512);
  memcpy(&disk[512], "EFI PART", 8);
  util::writeLE64(&disk[512 + 72], 2); // the entries
  util::writeLE32(&disk[512 + 80], 1);
  util::writeLE32(&disk[512 + 84], 128);
  uint8_t *entry = &disk[1024];
  entry[0] = 1;
  util::writeLE64(entry + 32, 40);
  // (last - first + 1) * 512 is 2^64 + 512.
  util::writeLE64(entry + 40, 40 + (uint64_t(1) << 55));
  archive::MemorySource source(disk);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(source, partitions, error));
  CHECK_EQ(partitions.size(), 1u);
  CHECK_EQ(partitions.at(0).scheme, "none");
}
