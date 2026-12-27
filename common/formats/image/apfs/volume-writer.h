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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_WRITER_H

// The volume of a new container: the records of the file-system tree, the
// extent reference and snapshot metadata trees, the volume superblock, the
// object maps of the volume and of the container, and the places of the data
// of the files.
//
// The blocks of the metadata come first and the data behind them. prepare()
// gives their numbers, build() puts them from a block that the caller
// chooses. Names and small attributes are in memory; the data of files, large
// attributes and resource forks stay in their sources.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/apfs/format.h"
#include "common/formats/image/volume-entry.h"

namespace image {
namespace apfs {

// The longest target of a symbolic link that macOS 27 creates.
const size_t MaxSymlinkTargetBytes = 1023;
// Attribute values up to this size are in the file-system tree, larger ones
// are data streams.
const size_t MaxEmbeddedAttributeBytes = 3800;

struct VolumeSettings {
  VolumeSettings() : time(0), caseSensitive(false), metadataLimit(0) {
    for (uint8_t &byte : uuid)
      byte = 0;
  }

  // The dates of the volume and of what the writer adds, in seconds since
  // 1970.
  int64_t time;
  bool caseSensitive;
  uint8_t uuid[16];
  // The most memory for the records of the trees.
  uint64_t metadataLimit;
};

// The data of a file, a large attribute or a resource fork: the bytes of
// 'source' at the start of 'block', which has zeros behind them up to the end
// of its last block.
struct DataExtent {
  uint64_t block;
  uint64_t size;
  std::shared_ptr<const archive::Source> source;
};

struct VolumeBlocks {
  VolumeBlocks() : objectMapBlock(0), nextObjectId(0) {}

  std::vector<Block> blocks;    // the metadata
  std::vector<DataExtent> data; // in the order of the blocks
  uint64_t objectMapBlock;      // that of the container
  uint64_t nextObjectId;        // nx_next_oid of the container superblock
};

class VolumeWriter {
public:
  VolumeWriter();
  ~VolumeWriter();

  // Checks the entries and counts the blocks. Entry 0 is the root folder; its
  // name is that of the volume, "untitled" if it is empty. Names that are
  // equal in a folder, and what APFS or macOS cannot store, are errors that
  // name the entry. The entries and settings must stay valid until build()
  // returns.
  bool prepare(const std::vector<VolumeInputEntry> &entries,
               const VolumeSettings &settings, std::string &error);

  // After prepare().
  uint64_t getMetadataBlocks() const;
  uint64_t getDataBlocks() const;

  // Makes the metadata in the getMetadataBlocks() blocks from 'firstBlock' and
  // places the data in the getDataBlocks() blocks behind them.
  bool build(uint64_t firstBlock, VolumeBlocks &volume, std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_WRITER_H
