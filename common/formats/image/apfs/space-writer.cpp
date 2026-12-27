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

#include "common/formats/image/apfs/space-writer.h"

#include <algorithm>

#include "common/formats/image/apfs/btree-writer.h"

namespace image {
namespace apfs {

namespace {

// The structure without the arrays behind it, version 1.
const uint32_t SpaceManagerSize = 2520;
const uint32_t CibsPerCab = 507;
const uint32_t FreeQueueOffset = 200;
const uint32_t FreeQueueSize = 40;
// Ends the list of the unused blocks of the ip bitmap ring.
const uint16_t NoRingBlock = 0xffff;

std::vector<uint8_t> makeBitmap(uint64_t used) {
  std::vector<uint8_t> bitmap(WriterBlockSize);
  std::fill_n(bitmap.begin(), static_cast<size_t>(used / 8), 0xff);

  if (used % 8 != 0)
    bitmap[static_cast<size_t>(used / 8)] =
        static_cast<uint8_t>((1u << used % 8) - 1);

  return bitmap;
}

void addBlock(std::vector<Block> &blocks, uint64_t number,
              std::vector<uint8_t> data) {
  Block block;
  block.number = number;
  block.data.swap(data);
  blocks.push_back(std::move(block));
}

// The chunk info blocks are the first blocks of the internal pool, the bitmaps
// of the chunks with used blocks follow. Returns the number of both.
uint64_t writeChunks(const Geometry &geometry, uint64_t usedBlocks,
                     std::vector<Block> &blocks) {
  const uint64_t firstBitmap = geometry.ipStart + geometry.cibs;
  uint64_t bitmaps = 0;

  for (uint32_t index = 0; index < geometry.cibs; ++index) {
    std::vector<uint8_t> cib(WriterBlockSize);
    const uint64_t first = static_cast<uint64_t>(index) * ChunksPerCib;
    const uint32_t count = static_cast<uint32_t>(
        std::min<uint64_t>(ChunksPerCib, geometry.chunks - first));
    util::writeLE32(&cib[32], index);
    util::writeLE32(&cib[36], count);

    for (uint32_t i = 0; i < count; ++i) {
      const uint64_t start = (first + i) * BlocksPerChunk;
      const uint64_t size =
          std::min<uint64_t>(BlocksPerChunk, geometry.blocks - start);
      const uint64_t used =
          usedBlocks > start ? std::min(size, usedBlocks - start) : 0;
      uint8_t *info = &cib[40 + 32 * i];
      util::writeLE64(info, WriterTransaction);
      util::writeLE64(info + 8, start);
      util::writeLE32(info + 16, static_cast<uint32_t>(size));
      util::writeLE32(info + 20, static_cast<uint32_t>(size - used));

      // A chunk without a bitmap is free.
      if (used != 0) {
        const uint64_t place = firstBitmap + bitmaps++;
        util::writeLE64(info + 24, place);
        addBlock(blocks, place, makeBitmap(used));
      }
    }

    const uint64_t place = geometry.ipStart + index;
    finishObject(cib.data(), cib.size(), place,
                 OBJECT_CHUNK_INFO_BLOCK | StoragePhysical, 0);
    addBlock(blocks, place, std::move(cib));
  }

  return geometry.cibs + bitmaps;
}

bool makeSpaceManager(const Geometry &geometry, uint64_t usedBlocks,
                      std::vector<uint8_t> &object, std::string &error) {
  // The arrays behind the structure: the transactions of the current bitmaps,
  // their places in the ring, the list of the unused ring blocks and the
  // addresses of the chunk info blocks. Each starts at a multiple of 8.
  const uint32_t transactions = SpaceManagerSize;
  const uint32_t current = transactions + 8 * geometry.ipBitmapBlocks;
  const uint32_t nextUnused =
      current +
      static_cast<uint32_t>(util::alignUp(2 * geometry.ipBitmapBlocks, 8));
  const uint32_t addresses =
      nextUnused +
      static_cast<uint32_t>(util::alignUp(2 * geometry.ipBitmapRingBlocks, 8));
  const uint32_t end = addresses + 8 * geometry.cibs;

  if (geometry.cabs != 0 || end > WriterBlockSize) {
    error = "the space manager of the APFS container is too large";
    return false;
  }

  object.assign(WriterBlockSize, 0);
  uint8_t *sm = object.data();
  util::writeLE32(sm + 32, WriterBlockSize);
  util::writeLE32(sm + 36, BlocksPerChunk);
  util::writeLE32(sm + 40, ChunksPerCib);
  util::writeLE32(sm + 44, CibsPerCab);
  // The main device. The second one, of a Fusion drive, has no blocks.
  util::writeLE64(sm + 48, geometry.blocks);
  util::writeLE64(sm + 56, geometry.chunks);
  util::writeLE32(sm + 64, geometry.cibs);
  util::writeLE32(sm + 68, geometry.cabs);
  util::writeLE64(sm + 72, geometry.blocks - usedBlocks);
  util::writeLE32(sm + 80, addresses);
  util::writeLE32(sm + 128, end);
  util::writeLE32(sm + 144, 1); // the version with the arrays
  util::writeLE32(sm + 148, IpBitmapVersions);
  util::writeLE64(sm + 152, geometry.ipBlocks);
  util::writeLE32(sm + 160, geometry.ipBitmapBlocks);
  util::writeLE32(sm + 164, geometry.ipBitmapRingBlocks);
  util::writeLE64(sm + 168, geometry.ipBitmapStart);
  util::writeLE64(sm + 176, geometry.ipStart);

  uint8_t *ipQueue = sm + FreeQueueOffset;
  util::writeLE64(ipQueue + 8, IpFreeQueueId);
  util::writeLE16(ipQueue + 24,
                  static_cast<uint16_t>(geometry.ipQueueNodeLimit));
  uint8_t *mainQueue = ipQueue + FreeQueueSize;
  util::writeLE64(mainQueue + 8, MainFreeQueueId);
  util::writeLE16(mainQueue + 24,
                  static_cast<uint16_t>(geometry.mainQueueNodeLimit));

  // The current bitmaps are at the start of the ring, the unused blocks are a
  // list of the rest.
  const uint32_t last = geometry.ipBitmapRingBlocks - 1;
  util::writeLE16(sm + 320, static_cast<uint16_t>(geometry.ipBitmapBlocks));
  util::writeLE16(sm + 322, static_cast<uint16_t>(last));
  util::writeLE32(sm + 324, transactions);
  util::writeLE32(sm + 328, current);
  util::writeLE32(sm + 332, nextUnused);
  util::writeLE32(sm + 336, 1); // sm_version
  util::writeLE32(sm + 340, SpaceManagerSize);

  for (uint32_t i = 0; i < geometry.ipBitmapBlocks; ++i) {
    util::writeLE64(sm + transactions + 8 * i, WriterTransaction);
    util::writeLE16(sm + current + 2 * i, static_cast<uint16_t>(i));
  }

  for (uint32_t i = 0; i <= last; ++i) {
    const bool linked = i >= geometry.ipBitmapBlocks && i != last;
    util::writeLE16(sm + nextUnused + 2 * i,
                    linked ? static_cast<uint16_t>(i + 1) : NoRingBlock);
  }

  for (uint32_t i = 0; i < geometry.cibs; ++i)
    util::writeLE64(sm + addresses + 8 * i, geometry.ipStart + i);

  finishObject(sm, object.size(), SpaceManagerId,
               OBJECT_SPACE_MANAGER | StorageEphemeral, 0);
  return true;
}

std::vector<uint8_t> makeEmptyFreeQueue(uint64_t id) {
  BTreeWriter tree(getFreeQueueKind());
  tree.pack();
  std::vector<std::vector<uint8_t>> nodes;
  tree.build(std::vector<uint64_t>(1, id), nodes);
  return nodes[0];
}

} // unnamed namespace

bool writeSpaceManager(const Geometry &geometry, uint64_t usedBlocks,
                       SpaceObjects &space, std::string &error) {
  if (usedBlocks > geometry.blocks) {
    error = "no space left in the APFS container";
    return false;
  }

  if (usedBlocks < geometry.metadataStart) {
    error = "the areas of the APFS container are not in use";
    return false;
  }

  SpaceObjects result;

  if (!makeSpaceManager(geometry, usedBlocks, result.spaceManager, error))
    return false;

  // At most a third of the internal pool.
  uint64_t ipUsed = writeChunks(geometry, usedBlocks, result.blocks);

  for (uint64_t i = 0; ipUsed != 0; ++i) {
    const uint64_t used = std::min<uint64_t>(ipUsed, BlocksPerChunk);
    addBlock(result.blocks, geometry.ipBitmapStart + i, makeBitmap(used));
    ipUsed -= used;
  }

  result.ipFreeQueue = makeEmptyFreeQueue(IpFreeQueueId);
  result.mainFreeQueue = makeEmptyFreeQueue(MainFreeQueueId);
  space = std::move(result);
  return true;
}

} // namespace apfs
} // namespace image
