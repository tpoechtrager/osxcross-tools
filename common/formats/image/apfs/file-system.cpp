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

#include "common/formats/image/apfs/file-system.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

namespace {

// The fields of the integrity object in front of the root hash.
const size_t MinRootHashOffset = 56;
const uint32_t MaxIntegrityVersion = 2;
const uint32_t SealBroken = 0x01;

enum HashType {
  HASH_SHA256 = 1,
  HASH_SHA512_256 = 2,
  HASH_SHA384 = 3,
  HASH_SHA512 = 4
};

// The upper 8 bits of the length of an extent are flags; none is defined.
const uint64_t ExtentLengthMask = 0x00ffffffffffffffull;

// Far above what a volume can hold; it keeps the sums below from
// overflowing.
const uint64_t MaxStreamSize = 1ull << 62;

} // unnamed namespace

FileSystem::FileSystem() : reader(nullptr) {}

Result FileSystem::open(Container &container, const VolumeInfo &info,
                        std::string &error) {
  if (!info.unsupported.empty()) {
    error = info.unsupported;
    return UNSUPPORTED;
  }

  reader = &container.reader();
  NodeCache &cache = container.nodeCache();
  bool unsupported = false;

  if (!map.open(*reader, cache, info.mapBlock, unsupported, error))
    return unsupported ? UNSUPPORTED : DAMAGED;

  if (info.sealed) {
    const Result result = readSeal(info, error);

    if (result != OPENED)
      return result;
  }

  TreeSource source;
  source.what = "file-system tree";
  source.root = info.rootId;
  source.type = info.rootType;
  source.subtype = OBJECT_FS_TREE;
  source.format = info.hashedNames ? KEY_RECORD_HASHED : KEY_RECORD;
  source.map = &map;
  source.hashAlgorithm = sealInfo.algorithm;
  source.rootHash = sealInfo.rootHash;

  if (!recordTree.open(*reader, cache, source, unsupported, error)) {
    if (sealInfo.broken)
      error += " (the seal of the volume is broken)";

    return unsupported ? UNSUPPORTED : DAMAGED;
  }

  if (info.sealed) {
    source = TreeSource();
    source.what = "extent tree";
    source.root = info.extentTreeId;
    source.type = info.extentTreeType;
    source.subtype = OBJECT_EXTENT_TREE;
    source.map = &map;

    if (!extentTree.open(*reader, cache, source, unsupported, error))
      return unsupported ? UNSUPPORTED : DAMAGED;
  }

  extentCursor.reset(new Cursor(info.sealed ? extentTree : recordTree));
  return OPENED;
}

Result FileSystem::readSeal(const VolumeInfo &info, std::string &error) {
  std::vector<uint8_t> object;

  if (!map.readObject("integrity object", info.integrityId, OBJECT_INTEGRITY,
                      object, error))
    return DAMAGED;

  const uint8_t *data = object.data();
  const uint32_t version = util::readLE32(data + 32);
  const uint32_t flags = util::readLE32(data + 36);
  const uint32_t type = util::readLE32(data + 40);
  const uint32_t offset = util::readLE32(data + 44);

  if (version == 0 || version > MaxIntegrityVersion ||
      (flags & ~SealBroken) != 0) {
    error = "unknown version or flags of the integrity object";
    return UNSUPPORTED;
  }

  switch (type) {
  case HASH_SHA256:
    sealInfo.algorithm = crypto::SHA256;
    break;
  case HASH_SHA384:
    sealInfo.algorithm = crypto::SHA384;
    break;
  case HASH_SHA512:
    sealInfo.algorithm = crypto::SHA512;
    break;
  case HASH_SHA512_256:
    error = "the volume is sealed with SHA-512/256, which is not supported";
    return UNSUPPORTED;
  default:
    error = "the volume is sealed with an unknown hash algorithm";
    return UNSUPPORTED;
  }

  const size_t size = crypto::getDigestSize(sealInfo.algorithm);

  if (offset < MinRootHashOffset || offset > object.size() - size) {
    error = "damaged integrity object: the root hash is outside of it";
    return DAMAGED;
  }

  sealInfo.sealed = true;
  sealInfo.brokenTransaction = util::readLE64(data + 48);
  sealInfo.broken =
      (flags & SealBroken) != 0 || sealInfo.brokenTransaction != 0;
  sealInfo.rootHash.assign(data + offset, data + offset + size);
  return OPENED;
}

bool FileSystem::findExtents(uint64_t stream, uint64_t size, size_t maxExtents,
                             std::vector<Extent> &extents, std::string &error) {
  extents.clear();

  const auto fail = [&](const char *reason) {
    error = "damaged data stream " + std::to_string(stream) + ": " + reason;
    return false;
  };

  if (size == 0)
    return true;

  if (size > MaxStreamSize || stream > RecordIdMask)
    return fail("invalid size or number");

  // The key and value of a sealed volume leave out the record type and, at
  // the end of the value, the encryption.
  const Key first = sealInfo.sealed ? Key(stream, 0)
                                    : makeRecordKey(stream, RECORD_FILE_EXTENT);
  const uint32_t expectedSize = sealInfo.sealed ? 16 : 24;
  const uint32_t blockBytes = reader->blockSize();
  uint64_t covered = 0;

  if (!extentCursor->seek(first, error))
    return false;

  while (covered < size) {
    if (!extentCursor->valid() || extentCursor->key().major != first.major)
      return fail("its extents end too early");

    if (extentCursor->key().minor != covered)
      return fail("its extents have a gap or overlap");

    uint32_t valueSize;
    const uint8_t *value = extentCursor->valueData(valueSize);

    if (valueSize != expectedSize)
      return fail("wrong size of an extent record");

    const uint64_t lengthAndFlags = util::readLE64(value);
    const uint64_t length = lengthAndFlags & ExtentLengthMask;
    const Extent extent = {util::readLE64(value + 8), length / blockBytes};

    if (length != lengthAndFlags)
      return fail("unknown flags of an extent");

    if (length == 0 || length % blockBytes != 0)
      return fail("invalid length of an extent");

    // Block 0 is the container superblock and marks a hole.
    if (extent.start != 0 && !reader->contains(extent.start, extent.count))
      return fail("an extent is outside of the container");

    Extent *last = extents.empty() ? nullptr : &extents.back();

    if (last != nullptr &&
        (last->start == 0 ? extent.start == 0
                          : extent.start == last->start + last->count)) {
      last->count += extent.count;
    } else {
      if (extents.size() >= maxExtents)
        return fail("too many extents");

      extents.push_back(extent);
    }

    covered += length;

    if (!extentCursor->next(error))
      return false;
  }

  // Space behind the end of the stream is allowed, two places for one byte are
  // not.
  if (extentCursor->valid() && extentCursor->key().major == first.major &&
      extentCursor->key().minor < covered)
    return fail("its extents have a gap or overlap");

  return true;
}

bool FileSystem::readStream(const std::vector<Extent> &extents, uint64_t offset,
                            uint8_t *buffer, size_t size,
                            std::string &error) const {
  const uint32_t blockBytes = reader->blockSize();

  for (const Extent &extent : extents) {
    if (size == 0)
      return true;

    const uint64_t length = extent.count * blockBytes;

    if (offset >= length) {
      offset -= length;
      continue;
    }

    const size_t part =
        static_cast<size_t>(std::min<uint64_t>(size, length - offset));

    if (extent.start == 0)
      memset(buffer, 0, part);
    else if (!reader->read(extent.start, offset, buffer, part, error))
      return false;

    buffer += part;
    size -= part;
    offset = 0;
  }

  if (size != 0) {
    error = "the read is not inside the data stream";
    return false;
  }

  return true;
}

} // namespace apfs
} // namespace image
