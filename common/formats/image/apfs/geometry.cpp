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

#include "common/formats/image/apfs/geometry.h"

#include <algorithm>

#include "common/formats/image/apfs/format.h"

namespace image {
namespace apfs {

namespace {

// All rules of this file were measured with newfs_apfs of macOS 27 on both
// sides of their steps. fsck_apfs accepts other node limits, but the kernel
// refuses to mount the container.

const uint64_t BlocksPerGiB = 1ull << 18;
const uint32_t MaxMainQueueNodes = 512;
const uint32_t MaxVolumes = 100;
// One volume per 512 MiB.
const uint64_t BlocksPerVolume = BlocksPerGiB / 2;
// The areas have room for this many checkpoints.
const uint32_t Checkpoints = 4;
// The entries of a checkpoint map block.
const uint32_t MapEntries = 101;

uint64_t divideUp(uint64_t value, uint64_t divisor) {
  return value / divisor + (value % divisor != 0 ? 1 : 0);
}

// A tree of two nodes does not exist: a root that is no leaf has two children.
uint32_t limitNodes(uint64_t nodes) {
  return static_cast<uint32_t>(nodes == 2 ? 3 : nodes);
}

uint32_t getMainQueueNodeLimit(uint64_t blocks) {
  if (blocks >= 4 * BlocksPerGiB)
    return MaxMainQueueNodes;

  return limitNodes(divideUp(blocks, blocks < BlocksPerGiB ? 4544 : 2272));
}

uint32_t getIpQueueNodeLimit(uint64_t chunks) {
  return limitNodes(divideUp(3 * chunks, 1127));
}

} // unnamed namespace

bool computeGeometry(uint64_t blocks, Geometry &geometry, std::string &error) {
  if (blocks > MaxContainerBlocks) {
    error = "an APFS container above 2 TiB is not supported";
    return false;
  }

  Geometry g;
  g.blocks = blocks;
  g.chunks = divideUp(blocks, BlocksPerChunk);
  g.cibs = static_cast<uint32_t>(divideUp(g.chunks, ChunksPerCib));
  g.cabs = 0;
  g.ipBlocks = 3 * (g.chunks + g.cibs + g.cabs);
  g.ipBitmapBlocks =
      static_cast<uint32_t>(divideUp(g.ipBlocks, BlocksPerChunk));
  g.ipBitmapRingBlocks = IpBitmapVersions * g.ipBitmapBlocks;
  g.maxVolumes = static_cast<uint32_t>(
      std::min<uint64_t>(divideUp(blocks, BlocksPerVolume), MaxVolumes));
  g.mainQueueNodeLimit = getMainQueueNodeLimit(blocks);
  g.ipQueueNodeLimit = getIpQueueNodeLimit(g.chunks);

  const uint32_t volumeBlocks = std::min<uint32_t>(g.mainQueueNodeLimit, 8);
  // The ephemeral blocks of a checkpoint. A checkpoint also has its maps and a
  // superblock in the descriptor area.
  const uint32_t ephemeral = 3 + g.ipQueueNodeLimit + g.mainQueueNodeLimit +
                             8 * g.maxVolumes * volumeBlocks;
  g.dataBlocks = Checkpoints * ephemeral;
  g.descriptorBlocks =
      Checkpoints *
      (static_cast<uint32_t>(divideUp(ephemeral, MapEntries)) + 1);
  // The blocks per volume, the ephemeral objects per volume and the version.
  g.ephemeralInfo = static_cast<uint64_t>(volumeBlocks) << 32 | 4 << 16 | 1;

  g.descriptorStart = 1;
  g.dataStart = g.descriptorStart + g.descriptorBlocks;
  g.ipBitmapStart = g.dataStart + g.dataBlocks;
  g.ipStart = g.ipBitmapStart + g.ipBitmapRingBlocks;
  g.metadataStart = g.ipStart + g.ipBlocks;

  if (blocks <= g.metadataStart) {
    error = "an APFS container of " + std::to_string(blocks) +
            " blocks is too small";
    return false;
  }

  geometry = g;
  return true;
}

} // namespace apfs
} // namespace image
