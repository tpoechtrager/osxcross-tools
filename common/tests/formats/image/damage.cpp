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
#include <algorithm>

#include "common/tests/harness/failing.h"
#include "common/tests/harness/fixtures.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"
#include "test-framework/test.h"

// The table of a disk and the trailer of an image are read with every byte of
// them changed. The readers must not read outside of their buffers, and an
// error comes with a reason.

namespace {

typedef std::vector<uint8_t> Bytes;

const uint8_t Changes[] = {0x01, 0x20, 0x80, 0xff};

} // unnamed namespace

TEST("partitions: every changed byte of the first sectors of a disk") {
  size_t tried = 0;

  for (const harness::Case &entry : harness::loadCases("partitions")) {
    if (entry.input.size() < 20000)
      continue;

    ut::Context context(entry.name);
    Bytes disk = entry.input;
    // The tables are in the first 34 sectors, the second GPT table at the
    // end of the disk is not looked at.
    const size_t head = 34 * 512;

    for (size_t i = 0; i < head; i++) {
      for (uint8_t change : Changes) {
        disk[i] ^= change;
        archive::MemorySource source(disk);
        std::vector<image::Partition> partitions;
        std::string error;
        bool ok = image::readPartitions(source, partitions, error);
        disk[i] ^= change;
        CHECK(ok);

        if (ok) {
          CHECK(!partitions.empty());

          for (const image::Partition &partition : partitions) {
            CHECK(!partition.scheme.empty());
            CHECK(partition.offset <= disk.size());
            CHECK(partition.size <= disk.size());
          }
        }

        tried++;
      }
    }
  }

  CHECK(tried > 20000);
}

TEST("partitions: disks that are cut short and a source that fails") {
  for (const harness::Case &entry : harness::loadCases("partitions")) {
    if (entry.input.size() < 20000)
      continue;

    ut::Context context(entry.name);

    for (size_t length : {size_t(0), size_t(1), size_t(511), size_t(512),
                          size_t(513), size_t(1024), size_t(1535),
                          size_t(4096), size_t(17407), size_t(17408),
                          size_t(100000)}) {
      archive::MemorySource source(entry.input.data(),
                                    std::min(length, entry.input.size()));
      std::vector<image::Partition> partitions;
      std::string error;
      bool ok = image::readPartitions(source, partitions, error);

      if (!ok)
        CHECK(!error.empty());
    }

    archive::MemorySource memory(entry.input);

    for (size_t good = 0; good < 8; good++) {
      harness::FailingSource source(memory, good);
      std::vector<image::Partition> partitions;
      std::string error;

      if (!image::readPartitions(source, partitions, error))
        CHECK(!error.empty());
    }
  }
}

TEST("udif: the end of an image changed at every byte, and cut short") {
  size_t tried = 0;

  for (const harness::Case &entry : harness::loadCases("udif")) {
    if (!entry.ok || entry.input.size() > 400000)
      continue;

    ut::Context context(entry.name);
    // The trailer (512 bytes) and the end of the property list before it.
    const size_t span = std::min<size_t>(entry.input.size(), 1200);
    Bytes image = entry.input;

    for (size_t back = 1; back <= span; back++) {
      const size_t i = image.size() - back;

      for (uint8_t change : Changes) {
        image[i] ^= change;
        archive::MemorySource source(image);
        image::UdifImage udif(1u << 20);
        std::string error;

        if (udif.open(source, error)) {
          Bytes out(std::min<uint64_t>(udif.size(), 70000));
          std::string ignored;
          udif.read(0, out.data(), out.size(), ignored);
        } else {
          CHECK(!error.empty());
        }

        image[i] ^= change;
        tried++;
      }
    }

    for (size_t cut = 1; cut <= span; cut++) {
      archive::MemorySource source(image.data(), image.size() - cut);
      image::UdifImage udif(1u << 20);
      std::string error;

      if (!udif.open(source, error))
        CHECK(!error.empty());

      tried++;
    }

    archive::MemorySource memory(entry.input);

    for (size_t good = 0; good < 10; good++) {
      harness::FailingSource source(memory, good);
      image::UdifImage udif(1u << 20);
      std::string error;

      if (!udif.open(source, error))
        CHECK(!error.empty());

      tried++;
    }
  }

  CHECK(tried > 5000);
}
