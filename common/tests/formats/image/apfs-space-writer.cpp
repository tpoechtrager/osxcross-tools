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

// The space manager and the checkpoint of a new container, checked by
// scripts/apfs-check.py, which shares nothing with the writer.

#include "common/formats/image/apfs/space-writer.h"

#include <algorithm>
#include <functional>

#include "common/base/platform/platform.h"
#include "common/formats/image/apfs/checkpoint-writer.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

using namespace image::apfs;

namespace {

typedef std::vector<uint8_t> Bytes;

// A container without volumes. Its object map is only a number.
struct Built {
  Built(uint64_t blockCount, uint64_t used) {
    std::string error;
    REQUIRE(computeGeometry(blockCount, geometry, error));

    if (used == 0)
      used = geometry.metadataStart + 1;

    REQUIRE(writeSpaceManager(geometry, used, space, error));
    ContainerContents contents;
    std::fill_n(contents.uuid, sizeof(contents.uuid), 0x5a);
    contents.objectMapBlock = geometry.metadataStart;
    contents.nextObjectId = ObjectIds().next();
    blocks = space.blocks;
    REQUIRE(writeCheckpoint(geometry, contents, space, blocks, error));
  }

  Bytes &operator[](uint64_t number) {
    for (Block &block : blocks) {
      if (block.number == number)
        return block.data;
    }

    FAIL("no block " + std::to_string(number));
  }

  // Changes a block and writes its checksum again.
  void change(uint64_t number, const std::function<void(uint8_t *)> &edit) {
    Bytes &data = (*this)[number];
    edit(data.data());
    util::writeLE64(data.data(), computeChecksum(data.data(), data.size()));
  }

  Geometry geometry;
  SpaceObjects space;
  std::vector<Block> blocks;
};

ut::RunResult runCheck(const Built &container) {
  const std::string path = ut::tmpDir() + "/container.blocks";
  Bytes file;

  for (const Block &block : container.blocks) {
    uint8_t number[8];
    util::writeLE64(number, block.number);
    file.insert(file.end(), number, number + 8);
    file.insert(file.end(), block.data.begin(), block.data.end());
  }

  REQUIRE(platform::writeFile(path, file));
  return ut::runProcess({harness::requirePython(), "-I",
                         UT_COMMON_DIR "/tests/scripts/apfs-check.py",
                         "--space", "--blocks", path},
                        {});
}

void checkContainer(uint64_t blocks, uint64_t used,
                    const std::string &expected) {
  ut::Context context(std::to_string(blocks) + " blocks");
  const ut::RunResult result = runCheck(Built(blocks, used));
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out, expected + "\n");
}

// The message for a container of which one block was changed.
std::string problem(uint64_t blocks, uint64_t Geometry::*area, uint64_t index,
                    const std::function<void(uint8_t *)> &edit) {
  Built container(blocks, 0);
  container.change(container.geometry.*area + index, edit);
  const ut::RunResult result = runCheck(container);
  CHECK_EQ(result.exitCode, 1);
  return result.err;
}

const size_t IpLimitOffset = 224;
const size_t MainLimitOffset = 264;

std::string limitProblem(uint64_t blocks, size_t offset, uint16_t limit) {
  return problem(blocks, &Geometry::dataStart, 0, [=](uint8_t *manager) {
    util::writeLE16(manager + offset, limit);
  });
}

} // unnamed namespace

TEST("APFS space manager and checkpoint") {
  checkContainer(84, 0,
                 "blocks=84 used=0-83 free=0 pool=2 ip-limit=1 main-limit=1 "
                 "next-id=1030");
  checkContainer(2560, 1001,
                 "blocks=2560 used=0-1000 free=1559 pool=2 ip-limit=1 "
                 "main-limit=1 next-id=1030");
  // The last chunk is short, and the first two are full.
  checkContainer(84581, 65536,
                 "blocks=84581 used=0-65535 free=19045 pool=3 ip-limit=1 "
                 "main-limit=19 next-id=1030");
  checkContainer(84581, 65537,
                 "blocks=84581 used=0-65536 free=19044 pool=4 ip-limit=1 "
                 "main-limit=19 next-id=1030");
  checkContainer(84581, 84581,
                 "blocks=84581 used=0-84580 free=0 pool=4 ip-limit=1 "
                 "main-limit=19 next-id=1030");
}

TEST("APFS space manager of large containers") {
  checkContainer(12288001, 40000,
                 "blocks=12288001 used=0-39999 free=12248001 pool=5 "
                 "ip-limit=3 main-limit=512 next-id=1030");
  // 1502 and 1503 chunks.
  checkContainer(49217536, 40000,
                 "blocks=49217536 used=0-39999 free=49177536 pool=14 "
                 "ip-limit=4 main-limit=512 next-id=1030");
  checkContainer(49217537, 40000,
                 "blocks=49217537 used=0-39999 free=49177537 pool=14 "
                 "ip-limit=5 main-limit=512 next-id=1030");
  // Two blocks of ip bitmap, 129 chunk info blocks, 2 TiB.
  checkContainer(355074049, 100000,
                 "blocks=355074049 used=0-99999 free=354974049 pool=91 "
                 "ip-limit=29 main-limit=512 next-id=1030");
  checkContainer(528482305, 100000,
                 "blocks=528482305 used=0-99999 free=528382305 pool=133 "
                 "ip-limit=43 main-limit=512 next-id=1030");
  checkContainer(MaxContainerBlocks, 100000,
                 "blocks=536870912 used=0-99999 free=536770912 pool=135 "
                 "ip-limit=44 main-limit=512 next-id=1030");
}

// macOS refuses to mount these containers, but fsck_apfs accepts them.
TEST("APFS check: node limits of the free queues") {
  struct Case {
    uint64_t blocks;
    size_t offset;
    uint16_t limit;
    const char *error;
  };
  static const Case Cases[] = {
      {84581, MainLimitOffset, 18, "main free queue is 18, expected 19"},
      {84581, MainLimitOffset, 20, "main free queue is 20, expected 19"},
      {12288001, IpLimitOffset, 1, "ip free queue is 1, expected 3"},
      {12288001, IpLimitOffset, 2, "ip free queue is 2, expected 3"},
      {12288001, IpLimitOffset, 4, "ip free queue is 4, expected 3"},
      {49217537, IpLimitOffset, 4, "ip free queue is 4, expected 5"},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.error);
    CHECK_CONTAINS(limitProblem(test.blocks, test.offset, test.limit),
                   std::string("the node limit of the ") + test.error);
  }
}

// The kernel takes them as they are; the checker does not.
TEST("APFS check: checkpoint indexes outside their areas") {
  for (const size_t offset : {136, 144}) {
    Built container(2560, 0);
    // In both superblocks: the index that is the size of its area.
    for (const uint64_t block :
         {uint64_t(0), container.geometry.descriptorStart +
                           uint64_t(1)}) {
      const uint32_t size = util::readLE32(
          &container[block][offset == 136 ? 104 : 108]);
      container.change(block, [=](uint8_t *superblock) {
        util::writeLE32(superblock + offset, size);
      });
    }

    CHECK_CONTAINS(runCheck(container).err, "is outside it");
  }
}

TEST("APFS check: damaged space management") {
  CHECK_CONTAINS(problem(2560, &Geometry::dataStart, 0,
                         [](uint8_t *manager) { ++manager[72]; }),
                 "the free blocks is 2477, expected 2476");
  CHECK_CONTAINS(
      problem(2560, &Geometry::ipStart, 0, [](uint8_t *info) { ++info[60]; }),
      "chunk 0: free blocks is 2477, expected 2476");
  CHECK_CONTAINS(problem(2560, &Geometry::descriptorStart, 0,
                         [](uint8_t *map) { map[32] = 0; }),
                 "the flags of the checkpoint map is 0, expected 1");

  Built container(2560, 0);
  container[container.geometry.ipBitmapStart][0] |= 4;
  CHECK_CONTAINS(runCheck(container).err, "the ip bitmap has the used blocks");

  container = Built(2560, 0);
  container[container.geometry.dataStart][3000] = 1;
  CHECK_CONTAINS(runCheck(container).err,
                 "wrong checksum of the ephemeral object");
}

TEST("APFS space manager: number of used blocks") {
  Geometry geometry;
  SpaceObjects space;
  std::string error;
  REQUIRE(computeGeometry(2560, geometry, error));
  CHECK(!writeSpaceManager(geometry, 2561, space, error));
  CHECK_CONTAINS(error, "no space left");
  CHECK(!writeSpaceManager(geometry, geometry.metadataStart - 1, space, error));
  CHECK_CONTAINS(error, "are not in use");
  CHECK(writeSpaceManager(geometry, 2560, space, error));
}

TEST("APFS checkpoint: wrong contents") {
  const Built container(2560, 0);
  const Geometry &geometry = container.geometry;
  std::vector<Block> blocks;
  std::string error;
  ContainerContents contents = ContainerContents();
  contents.objectMapBlock = geometry.metadataStart;
  // The identifier of the main free queue.
  contents.nextObjectId = 1029;
  CHECK(!writeCheckpoint(geometry, contents, container.space, blocks, error));
  CHECK_CONTAINS(error, "is in use");

  contents.nextObjectId = 1030;
  contents.objectMapBlock = geometry.metadataStart - 1;
  CHECK(!writeCheckpoint(geometry, contents, container.space, blocks, error));
  CHECK_CONTAINS(error, "wrong block");
  contents.objectMapBlock = geometry.blocks;
  CHECK(!writeCheckpoint(geometry, contents, container.space, blocks, error));

  contents.objectMapBlock = geometry.metadataStart;
  CHECK(!writeCheckpoint(geometry, contents, SpaceObjects(), blocks, error));
  CHECK_CONTAINS(error, "is missing");
  CHECK(blocks.empty());
}

TEST("APFS checkpoint: superblocks") {
  Built container(8192, 0);
  const Bytes &superblock = container[0];
  CHECK(superblock == container[2]);
  CHECK_EQ(std::string(&superblock[32], &superblock[36]), "NXSB");
  CHECK_EQ(util::toHex(&superblock[72], 16),
           "5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a");
  CHECK_EQ(util::readLE64(&superblock[160]), 155u);
  CHECK_EQ(util::readLE64(&superblock[184]), 1026u);
}

TEST("APFS object identifiers") {
  ObjectIds ids;
  CHECK_EQ(ids.next(), 1030u);
  CHECK_EQ(ids.take(), 1030u);
  CHECK_EQ(ids.take(), 1031u);
  CHECK_EQ(ids.next(), 1032u);
}
