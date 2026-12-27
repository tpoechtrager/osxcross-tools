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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FORMAT_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FORMAT_H

// What the parts of the APFS writer share: the block size, the identifiers of
// the objects and the blocks that the parts give to each other. The layouts of
// object headers, B-tree nodes and records are those of object.h, node.h and
// records.h.
//
// The writer makes one checkpoint. All its blocks are in use from the start of
// the container, in this order: the superblock, the checkpoint descriptor and
// data areas, the ip bitmap ring, the internal pool, the trees of the volume
// and its superblock, the object map of the container and the data of the
// files.

#include <cstdint>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/image/apfs/object.h"

namespace image {
namespace apfs {

// The flags of a B-tree (bt_flags) in the information at the end of its root.
enum TreeFlag {
  TREE_UINT64_KEYS = 0x01,
  TREE_SEQUENTIAL_INSERT = 0x02,
  TREE_ALLOW_GHOSTS = 0x04,
  TREE_EPHEMERAL = 0x08,
  TREE_PHYSICAL = 0x10,
  TREE_NONPERSISTENT = 0x20,
  TREE_UNALIGNED = 0x40,
  TREE_HASHED = 0x80,
  TREE_NO_HEADER = 0x100
};

const uint32_t WriterBlockSize = 4096;
// The transaction of every object of a new container.
const uint64_t WriterTransaction = 1;

// The identifier of a container superblock.
const uint64_t ContainerSuperblockId = 1;

// The identifiers of the ephemeral and virtual objects that a container always
// has, which share one sequence. They are those that newfs_apfs of macOS 27
// uses.
const uint64_t SpaceManagerId = 1024;
const uint64_t ReaperId = 1025;
const uint64_t VolumeSuperblockId = 1026;
const uint64_t IpFreeQueueId = 1027;
const uint64_t FsTreeRootId = 1028;
const uint64_t MainFreeQueueId = 1029;

// Gives the identifiers of further objects: the other nodes of the
// file-system tree. next() is nx_next_oid of the container superblock.
class ObjectIds {
public:
  ObjectIds() : unused(MainFreeQueueId + 1) {}

  uint64_t take() { return unused++; }
  uint64_t next() const { return unused; }

private:
  uint64_t unused;
};

// A block of the container and what is written there, WriterBlockSize bytes.
struct Block {
  uint64_t number;
  std::vector<uint8_t> data;
};

// Writes the header of the object of 'size' bytes, with its checksum. 'type'
// has the storage flags. Call it last: the checksum covers the whole object.
inline void finishObject(uint8_t *object, size_t size, uint64_t id,
                         uint32_t type, uint32_t subtype) {
  util::writeLE64(object + 8, id);
  util::writeLE64(object + 16, WriterTransaction);
  util::writeLE32(object + 24, type);
  util::writeLE32(object + 28, subtype);
  util::writeLE64(object, computeChecksum(object, size));
}

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FORMAT_H
