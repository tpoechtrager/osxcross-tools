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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CONTAINER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CONTAINER_H

// An APFS container, read only: the newest state that is complete, and its
// volumes. FileSystem (file-system.h) reads the trees of one volume.
//
// Block 0 is a copy of a superblock, which gives the size of the blocks and
// the checkpoint descriptor area. That area is a ring with the superblocks of
// the last transactions; the newest valid one is used. The checkpoint maps
// and the objects that they name (the space manager and others) are not
// needed for reading files and are not looked at.
//
// Threads: open() and everything that reads a tree (FileSystem, Cursor) are
// used by one thread at a time for the whole container, because the trees
// share a cache of nodes. reader() and FileSystem::readStream() only read
// blocks and can be used by several threads at once, also at the same time as
// the trees.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/apfs/node-cache.h"
#include "common/formats/image/apfs/object-map.h"
#include "common/formats/image/apfs/object.h"
#include "common/formats/image/apfs/volume-info.h"

namespace image {
namespace apfs {

enum Result {
  OPENED,
  // There is no container superblock.
  NOT_APFS,
  // It is valid but has something that this reader does not support.
  UNSUPPORTED,
  // It is damaged or cannot be read.
  DAMAGED
};

class Container {
public:
  explicit Container(size_t cacheBytes = DefaultNodeCacheBytes);

  Container(const Container &) = delete;
  Container &operator=(const Container &) = delete;

  // Whether 'source' starts with a container superblock with a valid
  // checksum. A source that cannot be read has none.
  static bool detect(const archive::Source &source);

  // 'source' is the partition or file of the container and must stay valid.
  // Call it once. 'error' is set unless the result is OPENED.
  Result open(const archive::Source &source, std::string &error);

  // If open() did not use the newest checkpoint: what was wrong and which one
  // it used. The user should see it, since later transactions can have
  // overwritten blocks of an older checkpoint. Else empty.
  const std::string &notice() const { return noticeText; }

  uint32_t blockSize() const { return blocks.blockSize(); }
  uint64_t blockCount() const { return blocks.blockCount(); }
  // The number of the checkpoint that is used.
  uint64_t transaction() const { return blocks.transaction(); }

  // All volumes in the order of the container, also those that cannot be read
  // (see VolumeInfo::unsupported).
  const std::vector<VolumeInfo> &volumes() const { return volumeList; }

  const ObjectReader &reader() const { return blocks; }
  NodeCache &nodeCache() { return cache; }

private:
  Result openCheckpoint(const archive::Source &source,
                        const std::vector<uint8_t> &superblock,
                        std::string &error);

  ObjectReader blocks;
  NodeCache cache;
  std::unique_ptr<ObjectMap> map;
  std::vector<VolumeInfo> volumeList;
  std::string noticeText;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_CONTAINER_H
