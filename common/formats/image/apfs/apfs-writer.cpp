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

#include "common/formats/image/apfs/apfs-writer.h"

#include <algorithm>
#include <cstring>

#include "common/formats/image/apfs/checkpoint-writer.h"
#include "common/formats/image/apfs/geometry.h"
#include "common/formats/image/apfs/space-writer.h"
#include "common/formats/image/apfs/volume-writer.h"

namespace image {

namespace {

const uint64_t SectorBytes = 512;
const uint64_t SectorsPerBlock = apfs::WriterBlockSize / SectorBytes;
// Of 4096 bytes: 10 MiB and 1 MiB.
const uint64_t MinFreeBlocks = 2560;
const uint64_t SizeStep = 256;

uint64_t roundUpToStep(uint64_t blocks) {
  return (blocks + SizeStep - 1) / SizeStep * SizeStep;
}

// The geometry of the smallest container with the free space that the default
// size has. The areas of the container grow with it.
bool chooseSize(uint64_t content, apfs::Geometry &geometry,
                std::string &error) {
  uint64_t blocks = roundUpToStep(content + MinFreeBlocks);

  for (;;) {
    if (!apfs::computeGeometry(blocks, geometry, error))
      return false;

    const uint64_t used = geometry.metadataStart + content;
    const uint64_t needed = roundUpToStep(
        used + std::max(MinFreeBlocks, (used + 9) / 10));

    if (needed <= blocks)
      return true;

    blocks = needed;
  }
}

void setUuid(uint8_t *out, const uint8_t *uuid) {
  std::copy(uuid, uuid + 16, out);
  out[6] = static_cast<uint8_t>((out[6] & 0x0f) | 0x40);
  out[8] = static_cast<uint8_t>((out[8] & 0x3f) | 0x80);
}

// A part of the container that is not zero.
struct Segment {
  uint64_t offset;
  uint64_t length;
  std::vector<uint8_t> bytes;
  std::shared_ptr<const archive::Source> source; // without bytes
};

} // unnamed namespace

struct ApfsWriter::Impl {
  Impl() : size(0), usedBytes(0) {}

  bool build(const std::vector<VolumeInputEntry> &entries,
             const ApfsVolumeOptions &options, std::string &error);
  void addBlocks(std::vector<apfs::Block> &blocks);

  std::vector<Segment> segments; // in the order of their offsets
  uint64_t size;
  uint64_t usedBytes;
};

void ApfsWriter::Impl::addBlocks(std::vector<apfs::Block> &blocks) {
  for (apfs::Block &block : blocks)
    segments.push_back(Segment{block.number * apfs::WriterBlockSize,
                               block.data.size(), std::move(block.data),
                               nullptr});

  blocks.clear();
}

bool ApfsWriter::Impl::build(const std::vector<VolumeInputEntry> &entries,
                             const ApfsVolumeOptions &options,
                             std::string &error) {
  apfs::VolumeSettings settings;
  settings.time = options.time;
  settings.caseSensitive = options.caseSensitive;
  settings.metadataLimit = options.metadataLimit;
  setUuid(settings.uuid, options.volumeUuid);
  apfs::VolumeWriter writer;

  if (!writer.prepare(entries, settings, error))
    return false;

  const uint64_t content =
      writer.getMetadataBlocks() + writer.getDataBlocks();
  apfs::Geometry geometry;

  if (options.sectors == 0) {
    if (!chooseSize(content, geometry, error))
      return false;

    size = geometry.blocks * apfs::WriterBlockSize;
  } else {
    const uint64_t blocks = options.sectors / SectorsPerBlock;
    const bool valid = apfs::computeGeometry(blocks, geometry, error);

    if (blocks <= apfs::MaxContainerBlocks &&
        (!valid || geometry.metadataStart + content > blocks)) {
      error = "No space left on device";
      return false;
    }

    if (!valid)
      return false;

    size = options.sectors * SectorBytes;
  }

  const uint64_t used = geometry.metadataStart + content;
  apfs::VolumeBlocks volume;
  apfs::SpaceObjects space;

  if (!writer.build(geometry.metadataStart, volume, error) ||
      !apfs::writeSpaceManager(geometry, used, space, error))
    return false;

  apfs::ContainerContents contents;
  setUuid(contents.uuid, options.containerUuid);
  contents.objectMapBlock = volume.objectMapBlock;
  contents.nextObjectId = volume.nextObjectId;
  std::vector<apfs::Block> checkpoint;

  if (!apfs::writeCheckpoint(geometry, contents, space, checkpoint, error))
    return false;

  addBlocks(checkpoint);
  addBlocks(space.blocks);
  addBlocks(volume.blocks);

  for (const apfs::DataExtent &extent : volume.data)
    segments.push_back(Segment{extent.block * apfs::WriterBlockSize,
                               extent.size, std::vector<uint8_t>(),
                               extent.source});

  std::sort(segments.begin(), segments.end(),
            [](const Segment &a, const Segment &b) {
              return a.offset < b.offset;
            });
  usedBytes = used * apfs::WriterBlockSize;
  return true;
}

ApfsWriter::ApfsWriter() : impl(new Impl) {}

ApfsWriter::~ApfsWriter() {}

bool ApfsWriter::build(const std::vector<VolumeInputEntry> &entries,
                       const ApfsVolumeOptions &options, std::string &error) {
  impl.reset(new Impl);
  return impl->build(entries, options, error);
}

uint64_t ApfsWriter::size() const { return impl->size; }

bool ApfsWriter::read(uint64_t offset, uint8_t *buffer, size_t count,
                      std::string &error) const {
  if (offset > size() || count > size() - offset) {
    error = "read outside of the volume";
    return false;
  }

  memset(buffer, 0, count);
  const uint64_t end = offset + count;
  const std::vector<Segment> &segments = impl->segments;
  // The first segment that ends behind the offset.
  std::vector<Segment>::const_iterator it = std::partition_point(
      segments.begin(), segments.end(), [offset](const Segment &segment) {
        return segment.offset + segment.length <= offset;
      });

  for (; it != segments.end() && it->offset < end; ++it) {
    const uint64_t from = std::max(offset, it->offset);
    const uint64_t to = std::min(end, it->offset + it->length);
    uint8_t *out = buffer + (from - offset);
    const size_t part = static_cast<size_t>(to - from);

    if (!it->source)
      memcpy(out, it->bytes.data() + (from - it->offset), part);
    else if (!it->source->read(from - it->offset, out, part, error))
      return false;
  }

  return true;
}

DiskVolume ApfsWriter::getDiskVolume() const {
  DiskVolume volume;
  volume.contents = this;
  volume.partitionType = "7c3457ef-0000-11aa-aa11-00306543ecac";
  volume.udifType = "Apple_APFS";

  if (impl->usedBytes < impl->size) {
    const ByteRange range = {impl->usedBytes, impl->size};
    volume.freeRanges.push_back(range);
  }

  return volume;
}

} // namespace image
