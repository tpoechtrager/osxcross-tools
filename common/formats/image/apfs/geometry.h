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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_GEOMETRY_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_GEOMETRY_H

// The sizes and places that follow from the number of blocks of a container,
// as newfs_apfs of macOS 27 chooses them.

#include <cstdint>
#include <string>

namespace image {
namespace apfs {

// 2 TiB. The space manager of a larger container needs more than one block.
const uint64_t MaxContainerBlocks = 1ull << 29;

// A chunk has the blocks of one bitmap block.
const uint32_t BlocksPerChunk = 32768;
const uint32_t ChunksPerCib = 126;
// The ip bitmap ring has room for this many versions of the bitmap.
const uint32_t IpBitmapVersions = 16;

struct Geometry {
  uint64_t blocks; // of the container
  uint64_t chunks; // of BlocksPerChunk blocks
  uint32_t cibs;   // chunk info blocks
  uint32_t cabs;   // cib address blocks
  uint64_t ipBlocks; // of the internal pool
  uint32_t ipBitmapBlocks;     // of the internal pool's bitmap
  uint32_t ipBitmapRingBlocks; // of the ring that holds its copies
  uint32_t maxVolumes;
  uint32_t mainQueueNodeLimit; // the kernel refuses other values
  uint32_t ipQueueNodeLimit;   // the same
  uint32_t descriptorBlocks;   // of the checkpoint descriptor area
  uint32_t dataBlocks;         // of the checkpoint data area
  uint64_t ephemeralInfo;      // nx_ephemeral_info[0]
  // The first blocks of the areas, which follow each other from block 1.
  uint64_t descriptorStart;
  uint64_t dataStart;
  uint64_t ipBitmapStart;
  uint64_t ipStart;
  // The first block behind the internal pool.
  uint64_t metadataStart;
};

// Fails for a number of blocks that is too small for a container or above
// MaxContainerBlocks.
bool computeGeometry(uint64_t blocks, Geometry &geometry, std::string &error);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_GEOMETRY_H
