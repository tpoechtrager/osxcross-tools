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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_H

// The objects of an APFS container: blocks with a header that has a checksum,
// an identifier, the transaction that wrote it and a type. The names and
// layouts are those of the Apple File System Reference (2020-06-22).
//
// All integers of APFS are little-endian.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {
namespace apfs {

// The block sizes of a container, which are also the limits of a B-tree node:
// the offsets in a node have 16 bits.
const uint32_t MinBlockSize = 4096;
const uint32_t MaxBlockSize = 65536;

const size_t ObjectHeaderSize = 32;

enum ObjectType {
  OBJECT_SUPERBLOCK = 0x01,
  OBJECT_BTREE = 0x02, // the root of a B-tree
  OBJECT_BTREE_NODE = 0x03,
  OBJECT_SPACE_MANAGER = 0x05,
  OBJECT_CIB_ADDRESS_BLOCK = 0x06,
  OBJECT_CHUNK_INFO_BLOCK = 0x07,
  OBJECT_FREE_QUEUE = 0x09,
  OBJECT_MAP = 0x0b,
  OBJECT_CHECKPOINT_MAP = 0x0c,
  OBJECT_VOLUME = 0x0d,
  OBJECT_FS_TREE = 0x0e,
  OBJECT_EXTENT_REFERENCE_TREE = 0x0f,
  OBJECT_SNAPSHOT_METADATA_TREE = 0x10,
  OBJECT_REAPER = 0x11,
  OBJECT_INTEGRITY = 0x1e,
  OBJECT_EXTENT_TREE = 0x1f
};

// The upper half of a type says how the object is found and stored.
const uint32_t ObjectTypeMask = 0x0000ffff;
const uint32_t StorageMask = 0xc0000000;
const uint32_t StorageVirtual = 0x00000000;  // through an object map
const uint32_t StoragePhysical = 0x40000000; // the identifier is the block
const uint32_t StorageEphemeral = 0x80000000;
const uint32_t ObjectNoHeader = 0x20000000;
const uint32_t ObjectEncrypted = 0x10000000;

struct ObjectHeader {
  uint64_t checksum;
  uint64_t id;
  uint64_t transaction;
  uint32_t type;
  uint32_t subtype;
};

// Reads the first ObjectHeaderSize bytes of an object.
ObjectHeader parseObjectHeader(const uint8_t *object);

// The Fletcher-64 checksum of an object of 'size' bytes (a multiple of 4, at
// most MaxBlockSize), without its first 8 bytes, which store it.
uint64_t computeChecksum(const uint8_t *object, size_t size);

// Reads blocks and objects of a container. The methods only read and may be
// called by several threads at once.
class ObjectReader {
public:
  ObjectReader()
      : source(nullptr), blockBytes(0), blocks(0), newestTransaction(0) {}

  // The container has 'blockCount' blocks of 'blockSize' bytes from offset 0
  // of 'source', which must stay valid. Objects with a transaction above
  // 'transaction' are refused.
  void init(const archive::Source &source, uint32_t blockSize,
            uint64_t blockCount, uint64_t transaction);

  uint32_t blockSize() const { return blockBytes; }
  uint64_t blockCount() const { return blocks; }
  uint64_t transaction() const { return newestTransaction; }

  // True if the blocks [block, block + count) are inside the container.
  bool contains(uint64_t block, uint64_t count) const {
    return block < blocks && count <= blocks - block;
  }

  // Reads 'size' bytes at 'offset' from the start of 'block', which may go on
  // in the blocks after it. Fails if the range is not in the container.
  bool read(uint64_t block, uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const;

  // Reads an object of 'size' bytes and checks its checksum, identifier,
  // type and transaction. 'type' is the whole type with the storage. 'what'
  // names the object in the message.
  bool readObject(const char *what, uint64_t block, uint32_t size, uint64_t id,
                  uint32_t type, uint32_t subtype, std::vector<uint8_t> &object,
                  std::string &error) const;

private:
  const archive::Source *source;
  uint32_t blockBytes;
  uint64_t blocks;
  uint64_t newestTransaction;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_H
