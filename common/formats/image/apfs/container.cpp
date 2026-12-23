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

#include "common/formats/image/apfs/container.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

namespace {

const size_t MaxVolumes = 100;
const size_t VolumeListOffset = 184;
const uint64_t SuperblockId = 1;

// A disk of 1 TB has a few hundred blocks.
const uint32_t MaxDescriptorBlocks = 1u << 16;

// The most checkpoints that are tried. The blocks of old ones are used again,
// so that there is little hope after the first few.
const size_t MaxCheckpoints = 16;

enum ContainerFeature {
  CONTAINER_VERSION_1 = 0x001,
  CONTAINER_VERSION_2 = 0x002,
  CONTAINER_FUSION = 0x100
};

bool isSuperblock(const uint8_t *block) {
  return memcmp(block + 32, "NXSB", 4) == 0;
}

// The object header and the magic were found; checks the rest that does not
// depend on the use of the superblock.
bool isValidSuperblock(const std::vector<uint8_t> &block) {
  const ObjectHeader header = parseObjectHeader(block.data());
  return isSuperblock(block.data()) && header.id == SuperblockId &&
         (header.type & ObjectTypeMask) == OBJECT_SUPERBLOCK &&
         util::readLE32(block.data() + 36) == block.size() &&
         computeChecksum(block.data(), block.size()) == header.checksum;
}

// Reads block 0. 'block' is empty if there is no superblock.
bool readFirstBlock(const archive::Source &source, std::vector<uint8_t> &block,
                    std::string &error) {
  block.clear();
  uint8_t head[40];

  if (source.size() < MinBlockSize)
    return true;

  if (!source.read(0, head, sizeof(head), error))
    return false;

  const uint32_t size = util::readLE32(head + 36);

  if (!isSuperblock(head) || size < MinBlockSize || size > MaxBlockSize ||
      (size & (size - 1)) != 0 || source.size() < size)
    return true;

  block.resize(size);

  if (!source.read(0, block.data(), size, error)) {
    block.clear();
    return false;
  }

  return true;
}

// Whether the features of the container allow reading it.
bool checkFeatures(const std::vector<uint8_t> &superblock, std::string &error) {
  const uint64_t features = util::readLE64(superblock.data() + 64);

  if ((features & CONTAINER_FUSION) != 0)
    error = "Fusion drives are not supported";
  else if ((features & CONTAINER_VERSION_1) != 0 ||
           (features & CONTAINER_VERSION_2) == 0)
    error = "the prerelease version 1 of APFS is not supported";
  else if (features != CONTAINER_VERSION_2)
    error = "the container has unknown incompatible features";
  else
    return true;

  return false;
}

} // unnamed namespace

Container::Container(size_t cacheBytes) : cache(cacheBytes) {}

bool Container::detect(const archive::Source &source) {
  std::vector<uint8_t> block;
  std::string error;
  return readFirstBlock(source, block, error) && !block.empty() &&
         isValidSuperblock(block);
}

Result Container::open(const archive::Source &source, std::string &error) {
  std::vector<uint8_t> first;

  if (!readFirstBlock(source, first, error))
    return DAMAGED;

  if (first.empty()) {
    error = "there is no APFS container";
    return NOT_APFS;
  }

  if (!isValidSuperblock(first)) {
    error = "the container superblock in block 0 is damaged";
    return DAMAGED;
  }

  // The place of the checkpoints depends on the format too.
  if (!checkFeatures(first, error))
    return UNSUPPORTED;

  const uint32_t blockBytes = static_cast<uint32_t>(first.size());
  const uint64_t sourceBlocks = source.size() / blockBytes;
  const uint32_t areaBlocks = util::readLE32(first.data() + 104);
  const uint64_t areaStart = util::readLE64(first.data() + 112);

  if ((areaBlocks & 0x80000000u) != 0) {
    error = "a checkpoint area in several parts is not supported";
    return UNSUPPORTED;
  }

  if (areaBlocks == 0 || areaBlocks > MaxDescriptorBlocks ||
      areaStart >= sourceBlocks || areaBlocks > sourceBlocks - areaStart) {
    error = "the checkpoint area is outside of the container";
    return DAMAGED;
  }

  struct Checkpoint {
    uint64_t transaction;
    uint64_t block;
  };
  std::vector<Checkpoint> checkpoints;
  std::vector<uint8_t> block(blockBytes);
  uint64_t damagedBlock = 0;
  std::string readError;

  for (uint32_t i = 0; i < areaBlocks; i++) {
    const uint64_t number = areaStart + i;

    if (!source.read(number * blockBytes, block.data(), blockBytes,
                     readError)) {
      damagedBlock = number;
      continue;
    }

    if (!isSuperblock(block.data()))
      continue;

    if (isValidSuperblock(block))
      checkpoints.push_back(
          Checkpoint{parseObjectHeader(block.data()).transaction, number});
    else
      damagedBlock = number;
  }

  if (checkpoints.empty()) {
    error = readError.empty() ? "there is no valid checkpoint"
                              : "cannot read a checkpoint: " + readError;
    return DAMAGED;
  }

  std::stable_sort(checkpoints.begin(), checkpoints.end(),
                   [](const Checkpoint &a, const Checkpoint &b) {
                     return a.transaction > b.transaction;
                   });

  const uint64_t firstTransaction = parseObjectHeader(first.data()).transaction;
  std::string problem;

  if (damagedBlock != 0)
    problem = "the checkpoint at block " + std::to_string(damagedBlock) +
              " is damaged";
  else if (firstTransaction > checkpoints[0].transaction)
    problem = "the checkpoint of transaction " +
              std::to_string(firstTransaction) + " is missing";

  if (checkpoints.size() > MaxCheckpoints)
    checkpoints.resize(MaxCheckpoints);

  for (size_t i = 0; i < checkpoints.size(); i++) {
    std::string reason;
    Result result = DAMAGED;

    if (source.read(checkpoints[i].block * blockBytes, block.data(), blockBytes,
                    reason))
      result = openCheckpoint(source, block, reason);

    if (result == OPENED) {
      if (!problem.empty())
        noticeText = problem + "; using the state of transaction " +
                     std::to_string(checkpoints[i].transaction) +
                     ", whose files may be damaged";

      return OPENED;
    }

    // An older checkpoint of a container that is not supported would only
    // hide that.
    if (i == 0) {
      error = reason;
      problem = "the newest checkpoint cannot be read (" + reason + ")";

      if (result == UNSUPPORTED)
        return UNSUPPORTED;
    }
  }

  return DAMAGED;
}

// Opens the object map and the volumes of one state of the container.
Result Container::openCheckpoint(const archive::Source &source,
                                 const std::vector<uint8_t> &superblock,
                                 std::string &error) {
  if (!checkFeatures(superblock, error))
    return UNSUPPORTED;

  const uint8_t *data = superblock.data();
  const uint32_t blockBytes = static_cast<uint32_t>(superblock.size());
  const uint64_t blockCount = util::readLE64(data + 40);

  if (blockCount == 0 || blockCount > source.size() / blockBytes) {
    error = "the container is larger than the image or partition";
    return DAMAGED;
  }

  volumeList.clear();
  map.reset(new ObjectMap);
  blocks.init(source, blockBytes, blockCount,
              parseObjectHeader(data).transaction);
  bool unsupported = false;

  if (!map->open(blocks, cache, util::readLE64(data + 160), unsupported, error))
    return unsupported ? UNSUPPORTED : DAMAGED;

  for (uint32_t i = 0; i < MaxVolumes; i++) {
    const uint64_t id = util::readLE64(data + VolumeListOffset + 8 * i);

    if (id == 0)
      continue;

    std::vector<uint8_t> volume;
    VolumeInfo info;

    if (!map->readObject("volume superblock", id, OBJECT_VOLUME, volume, error))
      return DAMAGED;

    if (!parseVolumeInfo(volume, i, info, error)) {
      error = "damaged volume superblock: " + error;
      return DAMAGED;
    }

    volumeList.push_back(info);
  }

  return OPENED;
}

} // namespace apfs
} // namespace image
