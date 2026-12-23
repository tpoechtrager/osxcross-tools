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

#include "common/formats/image/udif.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <thread>

#include "common/base/platform/platform.h"
#include "common/formats/compress/lzfse.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

namespace {

// The whole disk, or false if opening or reading fails.
bool readDisk(const Bytes &image, Bytes &disk, uint64_t cacheBytes,
              std::string &error, bool *unsupported = nullptr) {
  archive::MemorySource source(image);
  image::UdifImage udif(cacheBytes);

  if (!udif.open(source, error, unsupported))
    return false;

  disk.resize(static_cast<size_t>(udif.size()));
  return udif.read(0, disk.data(), disk.size(), error);
}

// A source that counts the reads of each offset and takes its time, so that
// two threads are in the same block at once.
class CountingSource : public archive::Source {
public:
  explicit CountingSource(const Bytes &data) : data(data) {}

  uint64_t size() const override { return data.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &error) const override {
    {
      platform::MutexLock lock(mutex);
      reads[offset]++;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return data.read(offset, buffer, count, error);
  }

  archive::MemorySource data;
  mutable platform::Mutex mutex;
  mutable std::map<uint64_t, int> reads;
};

} // unnamed namespace

TEST("udif decodes a block once when several threads want it") {
  const std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.name.compare(0, 5, "lzfse") == 0)
      continue;

    ut::Context context(entry.name);
    CountingSource source(entry.input);
    image::UdifImage udif(1u << 30);
    std::string error;
    REQUIRE(udif.open(source, error));
    source.reads.clear();
    std::atomic<int> wrong(0);
    std::vector<platform::Thread> threads(6);

    for (platform::Thread &thread : threads) {
      REQUIRE(thread.start([&]() {
        Bytes disk(static_cast<size_t>(udif.size()));
        std::string reason;

        if (!udif.read(0, disk.data(), disk.size(), reason) ||
            disk != entry.expected)
          wrong++;
      }));
    }

    for (platform::Thread &thread : threads)
      thread.join();

    CHECK_EQ(wrong.load(), 0);
    for (const image::UdifBlock &block : udif.blocks()) {
      if (block.type == image::UDIF_ZERO || block.type == image::UDIF_RAW ||
          block.type == image::UDIF_IGNORE)
        continue;

      CHECK_EQ(source.reads[block.offset], 1);
    }
  }
}

// The images are written by scripts/fixtures/udif.py with Python's zlib and
// bz2 and a small ADC encoder; the expected disk is what the writer was given.
TEST("udif reads the fixtures and refuses the broken ones") {
  std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    Bytes disk;
    std::string error;
    bool unsupported = false;
    bool ok = readDisk(entry.input, disk, 32u << 20, error, &unsupported);
    // The images with LZFSE blocks need the LZFSE library.
    const bool lzfse = entry.name.compare(0, 5, "lzfse") == 0;
    const bool expected = entry.ok && (!lzfse || compress::lzfseAvailable());
    CHECK_EQ(ok, expected);
    CHECK_EQ(unsupported, lzfse && !compress::lzfseAvailable());

    if (lzfse && !compress::lzfseAvailable())
      CHECK_CONTAINS(error, "LZFSE=1");

    if (ok && entry.ok)
      CHECK(disk == entry.expected);

    if (!ok)
      CHECK(!error.empty());
  }
}

// The bzip2 blocks are decoded by libbz2, the lzma blocks (xz streams) by
// liblzma. The fixtures are the only test.
TEST("udif gives a reason for each wrong bzip2 or lzma block") {
  struct Row {
    const char *name;
    const char *message;
  };
  const Row rows[] = {
      {"bzip2-corrupt-data", "corrupt bzip2 data"},
      {"bzip2-corrupt-header", "corrupt bzip2 data"},
      {"bzip2-corrupt-crc", "corrupt bzip2 data"},
      {"bzip2-truncated", "truncated bzip2 data"},
      {"bzip2-empty-block", "truncated bzip2 data"},
      {"bzip2-long-data", "too large"},
      {"bzip2-short-data", "wrong size"},
      {"bzip2-block-too-large", "too large"},
      {"lzma-corrupt-data", "corrupt xz data"},
      {"lzma-corrupt-header", "xz"},
      {"lzma-corrupt-check", "corrupt xz data"},
      {"lzma-truncated", "truncated xz data"},
      {"lzma-empty-block", "xz"},
      {"lzma-long-data", "too large"},
      {"lzma-short-data", "wrong size"},
  };
  std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const Row &row : rows) {
    ut::Context context(row.name);
    size_t found = 0;

    for (const harness::Case &entry : cases) {
      if (entry.name != row.name)
        continue;

      Bytes disk;
      std::string error;
      CHECK(!readDisk(entry.input, disk, 32u << 20, error));
      CHECK_CONTAINS(error, row.message);
      found++;
    }

    CHECK_EQ(found, static_cast<size_t>(1));
  }
}

TEST("udif gives a reason for each wrong LZFSE block") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE=1");

  struct Row {
    const char *name;
    const char *message;
  };
  const Row rows[] = {
      {"lzfse-truncated", "too large"},
      {"lzfse-long-data", "too large"},
      {"lzfse-short-data", "wrong size"},
      {"lzfse-corrupt-data", "LZFSE"},
  };
  std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const Row &row : rows) {
    ut::Context context(row.name);
    size_t found = 0;

    for (const harness::Case &entry : cases) {
      if (entry.name != row.name)
        continue;

      Bytes disk;
      std::string error;
      CHECK(!readDisk(entry.input, disk, 32u << 20, error));
      CHECK_CONTAINS(error, row.message);
      found++;
    }

    CHECK_EQ(found, static_cast<size_t>(1));
  }
}

TEST("udif reads ranges of any size and offset with a cache of one block") {
  std::vector<harness::Case> cases = harness::loadCases("udif");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || (entry.name.compare(0, 5, "lzfse") == 0 &&
                      !compress::lzfseAvailable()))
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    image::UdifImage udif(1);
    std::string error;
    REQUIRE(udif.open(source, error));
    CHECK_EQ(udif.size(), static_cast<uint64_t>(entry.expected.size()));
    uint32_t state = 12345;

    for (int i = 0; i < 300; i++) {
      state = state * 1103515245u + 12345u;
      uint64_t offset = (state >> 4) % (entry.expected.size() + 1);
      state = state * 1103515245u + 12345u;
      size_t size = (state >> 4) % 70000;
      size = static_cast<size_t>(std::min<uint64_t>(
          size, entry.expected.size() - offset));
      Bytes part(size);
      REQUIRE(udif.read(offset, part.data(), part.size(), error));
      CHECK(memcmp(part.data(), entry.expected.data() + offset, size) == 0);
    }

    // The end of the disk, and beyond it.
    Bytes none(1);
    CHECK(udif.read(entry.expected.size(), none.data(), 0, error));
    CHECK(!udif.read(entry.expected.size(), none.data(), 1, error));
    CHECK(!udif.read(entry.expected.size() + 5, none.data(), 0, error));
    checked++;
  }

  CHECK(checked >= 7);
}

TEST("udif lists the tables and blocks of an image") {
  std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const harness::Case &entry : cases) {
    if (entry.name != "all-types")
      continue;

    archive::MemorySource source(entry.input);
    image::UdifImage udif;
    std::string error;
    REQUIRE(udif.open(source, error));
    CHECK_EQ(udif.tables().size(), static_cast<size_t>(5));
    CHECK_EQ(udif.tables()[0].name, "Driver Descriptor Map (DDM : 0)");
    CHECK_EQ(udif.tables()[0].id, -1);
    CHECK_EQ(udif.tables()[1].sector, static_cast<uint64_t>(8));
    CHECK_EQ(udif.tables()[1].sectors, static_cast<uint64_t>(220));

    std::map<uint32_t, size_t> kinds;

    for (const image::UdifBlock &block : udif.blocks())
      kinds[block.type]++;

    // The comment block is not kept.
    CHECK_EQ(kinds[image::UDIF_ZERO], static_cast<size_t>(1));
    CHECK_EQ(kinds[image::UDIF_IGNORE], static_cast<size_t>(1));
    CHECK_EQ(kinds[image::UDIF_ZLIB], static_cast<size_t>(2));
    CHECK_EQ(kinds[image::UDIF_BZIP2], static_cast<size_t>(1));
    CHECK_EQ(kinds[image::UDIF_ADC], static_cast<size_t>(1));
    CHECK_EQ(kinds[image::UDIF_RAW], static_cast<size_t>(3));
    CHECK_EQ(kinds.count(image::UDIF_COMMENT), static_cast<size_t>(0));
  }
}

TEST("udif can be read by several threads at once") {
  std::vector<harness::Case> cases = harness::loadCases("udif");

  for (const harness::Case &entry : cases) {
    if (entry.name != "many-blocks")
      continue;

    archive::MemorySource source(entry.input);
    // A cache of about ten blocks, so that blocks are dropped all the time.
    image::UdifImage udif(10 * 4 * 512);
    std::string error;
    REQUIRE(udif.open(source, error));
    std::atomic<int> failures(0);
    platform::Thread threads[4];

    for (int t = 0; t < 4; t++) {
      threads[t].start([&, t]() {
        uint32_t state = 777 + t;

        for (int i = 0; i < 400; i++) {
          state = state * 1103515245u + 12345u;
          uint64_t offset = (state >> 4) % entry.expected.size();
          state = state * 1103515245u + 12345u;
          size_t size = std::min<size_t>((state >> 4) % 9000,
                                         entry.expected.size() - offset);
          Bytes part(size);
          std::string localError;

          if (!udif.read(offset, part.data(), size, localError) ||
              memcmp(part.data(), entry.expected.data() + offset, size) != 0)
            failures++;
        }
      });
    }

    for (int t = 0; t < 4; t++)
      threads[t].join();

    CHECK_EQ(failures.load(), 0);
  }
}
