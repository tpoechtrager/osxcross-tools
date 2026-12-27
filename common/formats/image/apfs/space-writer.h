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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_SPACE_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_SPACE_WRITER_H

// The space manager of a new container: which blocks are in use and the two
// free queues, which are empty.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/image/apfs/format.h"
#include "common/formats/image/apfs/geometry.h"

namespace image {
namespace apfs {

struct SpaceObjects {
  // The chunk info blocks and bitmaps in the internal pool and the blocks of
  // the ip bitmap ring that are not zero, with their places.
  std::vector<Block> blocks;
  // The ephemeral objects, which have no place yet: the space manager and the
  // roots of the free queues, each a whole object of one block with the
  // identifier of format.h.
  std::vector<uint8_t> spaceManager;
  std::vector<uint8_t> ipFreeQueue;
  std::vector<uint8_t> mainFreeQueue;
};

// The blocks 0 .. usedBlocks - 1 of the container are in use, which include
// those of the checkpoint areas, the ip bitmap ring and the internal pool.
bool writeSpaceManager(const Geometry &geometry, uint64_t usedBlocks,
                       SpaceObjects &space, std::string &error);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_SPACE_WRITER_H
