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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CHECKPOINT_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CHECKPOINT_WRITER_H

// The one checkpoint of a new container: the container superblock, the
// checkpoint map and the ephemeral objects.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/image/apfs/format.h"
#include "common/formats/image/apfs/geometry.h"
#include "common/formats/image/apfs/space-writer.h"

namespace image {
namespace apfs {

// What the container superblock needs to know about the rest.
struct ContainerContents {
  uint8_t uuid[16];
  // The block of the object map of the container, which has the volume
  // superblock under VolumeSuperblockId.
  uint64_t objectMapBlock;
  // nx_next_oid, see ObjectIds.
  uint64_t nextObjectId;
};

// Appends block 0, the checkpoint map and superblock in the descriptor area and
// the space manager, reaper and free queues in the data area. space.blocks are
// not appended.
bool writeCheckpoint(const Geometry &geometry,
                     const ContainerContents &contents,
                     const SpaceObjects &space, std::vector<Block> &blocks,
                     std::string &error);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CHECKPOINT_WRITER_H
