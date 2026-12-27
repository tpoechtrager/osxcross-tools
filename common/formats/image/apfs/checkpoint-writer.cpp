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

#include "common/formats/image/apfs/checkpoint-writer.h"

#include <algorithm>
#include <cstring>

namespace image {
namespace apfs {

namespace {

// The checkpoint map and the superblock.
const uint32_t DescriptorBlocks = 2;
const uint64_t ContainerVersion2 = 2; // an incompatible feature

std::vector<uint8_t> makeReaper() {
  std::vector<uint8_t> object(WriterBlockSize);
  util::writeLE64(&object[32], 1); // the next identifier
  util::writeLE32(&object[64], 1); // flags, always set
  // The rest of the block is a buffer for the state of the reaper.
  util::writeLE32(&object[108], WriterBlockSize - 112);
  finishObject(object.data(), object.size(), ReaperId,
               OBJECT_REAPER | StorageEphemeral, 0);
  return object;
}

std::vector<uint8_t> makeMap(const std::vector<Block> &ephemeral,
                             uint64_t number) {
  std::vector<uint8_t> map(WriterBlockSize);
  util::writeLE32(&map[32], 1); // flags: the last map of the checkpoint
  util::writeLE32(&map[36], static_cast<uint32_t>(ephemeral.size()));
  uint8_t *entry = &map[40];

  for (const Block &block : ephemeral) {
    const ObjectHeader header = parseObjectHeader(block.data.data());
    util::writeLE32(entry, header.type);
    util::writeLE32(entry + 4, header.subtype);
    util::writeLE32(entry + 8, static_cast<uint32_t>(block.data.size()));
    util::writeLE64(entry + 24, header.id);
    util::writeLE64(entry + 32, block.number);
    entry += 40;
  }

  finishObject(map.data(), map.size(), number,
               OBJECT_CHECKPOINT_MAP | StoragePhysical, 0);
  return map;
}

std::vector<uint8_t> makeSuperblock(const Geometry &geometry,
                                    const ContainerContents &contents,
                                    uint32_t ephemeralBlocks) {
  std::vector<uint8_t> object(WriterBlockSize);
  uint8_t *nx = object.data();
  memcpy(nx + 32, "NXSB", 4);
  util::writeLE32(nx + 36, WriterBlockSize);
  util::writeLE64(nx + 40, geometry.blocks);
  util::writeLE64(nx + 64, ContainerVersion2);
  memcpy(nx + 72, contents.uuid, sizeof(contents.uuid));
  util::writeLE64(nx + 88, contents.nextObjectId);
  util::writeLE64(nx + 96, WriterTransaction + 1);
  util::writeLE32(nx + 104, geometry.descriptorBlocks);
  util::writeLE32(nx + 108, geometry.dataBlocks);
  util::writeLE64(nx + 112, geometry.descriptorStart);
  util::writeLE64(nx + 120, geometry.dataStart);
  // The index of the next free block of both areas, then the first block and
  // the number of blocks of this checkpoint.
  util::writeLE32(nx + 128, DescriptorBlocks);
  util::writeLE32(nx + 132, ephemeralBlocks);
  util::writeLE32(nx + 136, 0);
  util::writeLE32(nx + 140, DescriptorBlocks);
  util::writeLE32(nx + 144, 0);
  util::writeLE32(nx + 148, ephemeralBlocks);
  util::writeLE64(nx + 152, SpaceManagerId);
  util::writeLE64(nx + 160, contents.objectMapBlock);
  util::writeLE64(nx + 168, ReaperId);
  util::writeLE32(nx + 180, geometry.maxVolumes);
  util::writeLE64(nx + 184, VolumeSuperblockId);
  util::writeLE64(nx + 1312, geometry.ephemeralInfo);
  finishObject(nx, object.size(), ContainerSuperblockId,
               OBJECT_SUPERBLOCK | StorageEphemeral, 0);
  return object;
}

} // unnamed namespace

bool writeCheckpoint(const Geometry &geometry,
                     const ContainerContents &contents,
                     const SpaceObjects &space, std::vector<Block> &blocks,
                     std::string &error) {
  if (contents.objectMapBlock < geometry.metadataStart ||
      contents.objectMapBlock >= geometry.blocks) {
    error = "the object map of the APFS container is at a wrong block";
    return false;
  }

  if (contents.nextObjectId <= MainFreeQueueId) {
    error = "the next object identifier of the APFS container is in use";
    return false;
  }

  std::vector<Block> ephemeral(4);
  ephemeral[0].data = space.spaceManager;
  ephemeral[1].data = makeReaper();
  ephemeral[2].data = space.ipFreeQueue;
  ephemeral[3].data = space.mainFreeQueue;

  for (size_t i = 0; i < ephemeral.size(); ++i) {
    if (ephemeral[i].data.size() != WriterBlockSize) {
      error = "an object of the APFS checkpoint is missing";
      return false;
    }

    ephemeral[i].number = geometry.dataStart + i;
  }

  Block map;
  map.number = geometry.descriptorStart;
  map.data = makeMap(ephemeral, map.number);

  Block superblock;
  superblock.data = makeSuperblock(geometry, contents,
                                   static_cast<uint32_t>(ephemeral.size()));
  superblock.number = 0;
  blocks.push_back(superblock);
  blocks.push_back(std::move(map));
  superblock.number = geometry.descriptorStart + 1;
  blocks.push_back(std::move(superblock));

  for (Block &block : ephemeral)
    blocks.push_back(std::move(block));

  return true;
}

} // namespace apfs
} // namespace image
