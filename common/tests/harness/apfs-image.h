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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_APFS_IMAGE_H
#define OSXCROSS_COMMON_TESTS_HARNESS_APFS_IMAGE_H

// A small APFS container for the tests and the fuzz target, written from the
// Apple File System Reference and, for sealed volumes, from what real images
// have. A test changes bytes of it and calls finish(), so that the reader
// gets past the checksums and hashes to the check that is tested.
//
// The blocks:
//
//   0       a copy of the newest superblock
//   1 - 4   the checkpoint descriptor area: transaction 5, then 4
//   5, 6    the object map of the container and its tree, for transaction 5
//   7, 8    the same for transaction 4
//   9       the volume superblock
//   10, 11  the object map of the volume and its tree
//   12      the integrity object (sealed)
//   13      the extent tree (sealed)
//   14      the root of the file-system tree, the other nodes behind it
//   DataBlock to BlockCount - 1: file data, block n is filled with byte n
//
// Header only: the Makefile of the fuzz targets does not build the harness.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

namespace harness {
namespace apfs {

const size_t BlockSize = 4096;
const size_t BlockCount = 96;

// The blocks.
const size_t SuperblockNewest = 2;
const size_t SuperblockOlder = 4;
const size_t MapNewest = 5;
const size_t MapTreeNewest = 6;
const size_t MapOlder = 7;
const size_t VolumeBlock = 9;
const size_t VolumeMap = 10;
const size_t VolumeMapTree = 11;
const size_t Integrity = 12;
const size_t ExtentTree = 13;
const size_t RootNode = 14;
const size_t DataBlock = 84;

const uint64_t Transaction = 5;
const uint64_t VolumeId = 1026;
const uint64_t IntegrityId = 1034;
const uint64_t RootId = 1036;

// The storage of an object in its type.
const uint32_t Physical = 0x40000000;
const uint32_t Ephemeral = 0x80000000;

struct Record {
  util::Bytes key;
  util::Bytes value;
};

inline void appendLE(util::Bytes &bytes, uint64_t value, size_t size) {
  for (size_t i = 0; i < size; i++)
    bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

// A record of a file-system tree; 'rest' is the key after the first word.
inline Record makeRecord(uint64_t id, unsigned type,
                         const util::Bytes &rest = util::Bytes(),
                         const util::Bytes &value = util::Bytes(4)) {
  Record record;
  appendLE(record.key, id | static_cast<uint64_t>(type) << 60, 8);
  util::append(record.key, rest);
  record.value = value;
  return record;
}

inline util::Bytes numberLE(uint64_t value) {
  util::Bytes bytes;
  appendLE(bytes, value, 8);
  return bytes;
}

inline util::Bytes textBytes(const std::string &text) {
  return util::Bytes(text.begin(), text.end());
}

// The types of the records of files.
enum FileRecord {
  FILE_INODE = 3,
  FILE_ATTRIBUTE = 4,
  FILE_EXTENT = 8,
  FILE_NAME = 9,
  FILE_HASH = 13
};

// An entry of the directory 'parent' on a volume with hashed names. The hash
// is any number of 22 bits; the entries are in its order. 'type' is the upper
// 4 bits of a mode.
inline Record makeName(uint64_t parent, uint32_t hash, const std::string &name,
                       uint64_t inode, unsigned type) {
  util::Bytes rest;
  appendLE(rest, hash << 10 | (name.size() + 1), 4);
  util::append(rest, textBytes(name));
  rest.push_back(0);
  Record record = makeRecord(parent, FILE_NAME, rest, numberLE(inode));
  appendLE(record.value, 0, 8);
  appendLE(record.value, type, 2);
  return record;
}

// An inode whose data stream has its own number. Without a stream, 'size' is
// 0. 'uncompressed' is not 0 for a compressed file.
inline Record makeInode(uint64_t id, uint64_t parent, unsigned mode,
                        uint64_t size, uint64_t uncompressed = 0) {
  Record record = makeRecord(id, FILE_INODE, util::Bytes(), numberLE(parent));
  util::Bytes &value = record.value;
  appendLE(value, id, 8);

  for (int i = 0; i < 4; i++)
    appendLE(value, 1700000000000000000ull, 8);

  appendLE(value, uncompressed != 0 ? 0x40000 : 0x8000, 8);
  appendLE(value, 1, 4);
  appendLE(value, 0, 8);
  appendLE(value, uncompressed != 0 ? 0x20 : 0, 4);
  appendLE(value, 501, 4);
  appendLE(value, 20, 4);
  appendLE(value, mode, 2);
  appendLE(value, 0, 2);
  appendLE(value, uncompressed, 8);

  if (size != 0) {
    // One extended field: the data stream.
    appendLE(value, 1, 2);
    appendLE(value, 40, 2);
    appendLE(value, 8 | 0x20 << 8 | 40 << 16, 4);
    appendLE(value, size, 8);
    value.resize(value.size() + 32);
  }

  return record;
}

inline Record makeAttribute(uint64_t id, const std::string &name,
                            const util::Bytes &value, unsigned flags = 2) {
  util::Bytes rest;
  appendLE(rest, name.size() + 1, 2);
  util::append(rest, textBytes(name));
  rest.push_back(0);
  Record record = makeRecord(id, FILE_ATTRIBUTE, rest, util::Bytes());
  appendLE(record.value, flags, 2);
  appendLE(record.value, value.size(), 2);
  util::append(record.value, value);
  return record;
}

inline Record makeStreamAttribute(uint64_t id, const std::string &name,
                                  uint64_t stream, uint64_t size) {
  util::Bytes value = numberLE(stream);
  appendLE(value, size, 8);
  value.resize(48);
  return makeAttribute(id, name, value, 1);
}

// The hash of 'data', whole blocks that start at 'offset' of a stream.
inline Record makeHash(uint64_t stream, uint64_t offset,
                       const util::Bytes &data) {
  util::Bytes value;
  appendLE(value, data.size() / BlockSize, 2);
  value.push_back(32);
  util::append(value, crypto::hash(crypto::SHA256, data));
  return makeRecord(stream, FILE_HASH, numberLE(1ull << 56 | offset), value);
}

// The extent of a volume that is not sealed.
inline Record makeExtent(uint64_t stream, uint64_t offset, uint64_t length,
                         uint64_t block) {
  util::Bytes value = numberLE(length);
  appendLE(value, block, 8);
  appendLE(value, 0, 8);
  return makeRecord(stream, FILE_EXTENT, numberLE(offset), value);
}

class Image {
public:
  struct Extent {
    uint64_t stream;
    uint64_t offset;
    uint64_t length;
    uint64_t block;
  };

  struct Options {
    Options() : sealed(false), leafRecords(4), fanout(3) {}

    bool sealed;
    // The most records of a leaf and of an index node.
    size_t leafRecords;
    size_t fanout;
    std::vector<Record> records; // sorted
    std::vector<Extent> extents; // sorted
  };

  explicit Image(const Options &options) : options(options) {
    data.resize(BlockSize * BlockCount);

    for (size_t i = DataBlock; i < BlockCount; i++)
      memset(block(i), static_cast<int>(i), BlockSize);

    writeFileSystem();
    writeVolume();
    writeContainer(MapNewest, SuperblockNewest, Transaction);
    writeContainer(MapOlder, SuperblockOlder, Transaction - 1);
    finish();
  }

  uint8_t *block(size_t number) { return &data[number * BlockSize]; }

  void put16(size_t number, size_t offset, uint16_t value) {
    block(number)[offset] = static_cast<uint8_t>(value);
    block(number)[offset + 1] = static_cast<uint8_t>(value >> 8);
  }
  void put32(size_t number, size_t offset, uint32_t value) {
    util::writeLE32(block(number) + offset, value);
  }
  void put64(size_t number, size_t offset, uint64_t value) {
    util::writeLE64(block(number) + offset, value);
  }

  // Changes both superblocks and the copy in block 0.
  void putSuperblocks64(size_t offset, uint64_t value) {
    put64(SuperblockNewest, offset, value);
    put64(SuperblockOlder, offset, value);
    copySuperblock = true;
  }

  // Writes the hashes of the nodes from the leaves to the root and the
  // checksums of all objects again.
  void finish() {
    // The nodes were written from the leaves to the root.
    for (const Child &child : children) {
      const util::Bytes hash = hashBlock(child.block);
      memcpy(block(child.parent) + child.offset, hash.data(), hash.size());
    }

    if (options.sealed) {
      const util::Bytes hash = hashBlock(RootNode);
      memcpy(block(Integrity) + 128, hash.data(), hash.size());
    }

    if (copySuperblock)
      memcpy(block(0), block(SuperblockNewest), BlockSize);

    for (size_t i = 0; i < DataBlock; i++) {
      if (hasHeader[i])
        writeChecksum(block(i));
    }
  }

  // As in the reference: the sums of all 32-bit words with the two that are
  // stored in front are 0.
  static void writeChecksum(uint8_t *object) {
    uint64_t low = 0;
    uint64_t high = 0;

    for (size_t i = 8; i < BlockSize; i += 4) {
      low = (low + util::readLE32(object + i)) % 0xffffffffu;
      high = (high + low) % 0xffffffffu;
    }

    const uint64_t first = 0xffffffffu - (low + high) % 0xffffffffu;
    const uint64_t second = 0xffffffffu - (low + first) % 0xffffffffu;
    util::writeLE64(object, second << 32 | first);
  }

  // The place of record 'index' in the table of contents of a node.
  size_t entryOffset(size_t number, size_t index) {
    const bool fixed = (block(number)[32] & 4) != 0;
    return 56 + index * (fixed ? 4 : 8);
  }

  // The place of the value of record 'index' in its block.
  size_t valueOffset(size_t number, size_t index) {
    const uint8_t *node = block(number);
    const bool fixed = (node[32] & 4) != 0;
    const size_t end = BlockSize - ((node[32] & 1) != 0 ? 40 : 0);
    return end -
           util::readLE16(node + entryOffset(number, index) + (fixed ? 2 : 4));
  }

  size_t keyOffset(size_t number, size_t index) {
    const uint8_t *node = block(number);
    return 56 + util::readLE16(node + 42) +
           util::readLE16(node + entryOffset(number, index));
  }

  util::Bytes data;
  // The blocks of the nodes of the file-system tree, the leaves first and the
  // root last.
  std::vector<size_t> nodes;

private:
  struct Child {
    size_t block;
    size_t parent;
    size_t offset; // of the hash in the parent
  };

  struct NodeInfo {
    size_t block;
    util::Bytes firstKey;
  };

  void header(size_t number, uint64_t id, uint64_t transaction, uint32_t type,
              uint32_t subtype) {
    put64(number, 8, id);
    put64(number, 16, transaction);
    put32(number, 24, type);
    put32(number, 28, subtype);
    hasHeader[number] = true;
  }

  util::Bytes hashBlock(size_t number) {
    return crypto::hash(crypto::SHA256, block(number), BlockSize);
  }

  // Writes everything of a node but the object header.
  void writeNode(size_t number, const std::vector<Record> &records,
                 unsigned level, bool root, bool fixed, uint16_t moreFlags) {
    const size_t entry = fixed ? 4 : 8;
    const size_t end = BlockSize - (root ? 40 : 0);
    const size_t keys = 56 + records.size() * entry;
    size_t keyEnd = keys;
    size_t valueStart = end;

    for (size_t i = 0; i < records.size(); i++) {
      const Record &record = records[i];
      valueStart -= record.value.size();
      memcpy(block(number) + keyEnd, record.key.data(), record.key.size());
      memcpy(block(number) + valueStart, record.value.data(),
             record.value.size());
      const uint16_t keyPlace = static_cast<uint16_t>(keyEnd - keys);
      const uint16_t valuePlace = static_cast<uint16_t>(end - valueStart);
      keyEnd += record.key.size();

      if (fixed) {
        put16(number, 56 + 4 * i, keyPlace);
        put16(number, 58 + 4 * i, valuePlace);
      } else {
        put16(number, 56 + 8 * i, keyPlace);
        put16(number, 58 + 8 * i, static_cast<uint16_t>(record.key.size()));
        put16(number, 60 + 8 * i, valuePlace);
        put16(number, 62 + 8 * i, static_cast<uint16_t>(record.value.size()));
      }
    }

    put16(number, 32,
          static_cast<uint16_t>((root ? 1 : 0) | (level == 0 ? 2 : 0) |
                                (fixed ? 4 : 0) | moreFlags));
    put16(number, 34, static_cast<uint16_t>(level));
    put32(number, 36, static_cast<uint32_t>(records.size()));
    put16(number, 42, static_cast<uint16_t>(records.size() * entry));
    put16(number, 44, static_cast<uint16_t>(keyEnd - keys));
    put16(number, 46, static_cast<uint16_t>(valueStart - keyEnd));
    put32(number, 48, 0xffff);
    put32(number, 52, 0xffff);
  }

  void writeInfo(size_t number, uint32_t flags, uint32_t size, uint64_t records,
                 uint64_t nodeCount) {
    const size_t at = BlockSize - 40;
    put32(number, at, flags);
    put32(number, at + 4, BlockSize);
    put32(number, at + 8, size);
    put32(number, at + 12, size);
    put64(number, at + 24, records);
    put64(number, at + 32, nodeCount);
  }

  // A tree of one node with keys and values of 16 bytes.
  void writePairTree(size_t number, uint32_t subtype,
                     const std::vector<Record> &records) {
    writeNode(number, records, 0, /*root=*/true, /*fixed=*/true, 0);
    writeInfo(number, 0x12, 16, records.size(), 1);
    header(number, number, 3, Physical | 2, subtype);
  }

  void writeObjectMap(size_t number, uint32_t flags,
                      const std::vector<Record> &records) {
    put32(number, 32, flags);
    put32(number, 40, Physical | 2);
    put32(number, 44, Physical | 2);
    put64(number, 48, number + 1);
    header(number, number, 3, Physical | 0x0b, 0);
    writePairTree(number + 1, 0x0b, records);
  }

  static Record mapEntry(uint64_t id, uint64_t transaction, uint32_t flags,
                         uint64_t block) {
    Record record;
    appendLE(record.key, id, 8);
    appendLE(record.key, transaction, 8);
    appendLE(record.value, flags, 4);
    appendLE(record.value, BlockSize, 4);
    appendLE(record.value, block, 8);
    return record;
  }

  // Node n of the tree has the identifier RootId + n; the root is node 0.
  uint64_t childNumber(size_t number) const {
    const uint64_t place = number - RootNode;
    return options.sealed ? place : RootId + place;
  }

  void writeFileSystem() {
    const uint16_t flags = options.sealed ? 0x18 : 0;
    const std::vector<Record> &records = options.records;
    std::vector<NodeInfo> level;
    size_t next = RootNode + 1;
    size_t start = 0;

    while (records.size() > options.leafRecords && start < records.size()) {
      const size_t end = std::min(records.size(), start + options.leafRecords);
      const std::vector<Record> part(records.begin() + start,
                                     records.begin() + end);
      writeNode(next, part, 0, /*root=*/false, /*fixed=*/false, flags);
      level.push_back(NodeInfo{next++, part[0].key});
      start = end;
    }

    unsigned height = 0;

    while (level.size() > options.fanout) {
      std::vector<NodeInfo> above;
      height++;

      for (size_t i = 0; i < level.size(); i += options.fanout) {
        const std::vector<NodeInfo> part(
            level.begin() + i,
            level.begin() + std::min(level.size(), i + options.fanout));
        writeIndex(next, part, height, /*root=*/false, flags);
        above.push_back(NodeInfo{next++, part[0].firstKey});
      }

      level = above;
    }

    if (level.empty())
      writeNode(RootNode, records, 0, /*root=*/true, /*fixed=*/false, flags);
    else
      writeIndex(RootNode, level, height + 1, /*root=*/true, flags);

    writeInfo(RootNode, options.sealed ? 0x1c2 : 0x42, 0, records.size(),
              next - RootNode);

    for (size_t i = RootNode + 1; i < next; i++)
      nodes.push_back(i);

    nodes.push_back(RootNode);

    if (!options.sealed) {
      for (size_t i : nodes)
        header(i, RootId + (i - RootNode), 3, i == RootNode ? 2 : 3, 0x0e);
    }
  }

  void writeIndex(size_t number, const std::vector<NodeInfo> &part,
                  unsigned height, bool root, uint16_t flags) {
    std::vector<Record> records;

    for (const NodeInfo &child : part) {
      Record record;
      record.key = child.firstKey;
      appendLE(record.value, childNumber(child.block), 8);

      if (options.sealed)
        record.value.resize(40);

      records.push_back(record);
    }

    writeNode(number, records, height, root, /*fixed=*/false, flags);

    if (options.sealed) {
      for (size_t i = 0; i < part.size(); i++)
        children.push_back(
            Child{part[i].block, number, valueOffset(number, i) + 8});
    }
  }

  void writeVolume() {
    std::vector<Record> map;

    if (options.sealed) {
      std::vector<Record> records;

      for (const Extent &extent : options.extents) {
        Record record;
        appendLE(record.key, extent.stream, 8);
        appendLE(record.key, extent.offset, 8);
        appendLE(record.value, extent.length, 8);
        appendLE(record.value, extent.block, 8);
        records.push_back(record);
      }

      writePairTree(ExtentTree, 0x1f, records);
      put32(Integrity, 32, 2);
      put32(Integrity, 40, 1);
      put32(Integrity, 44, 128);
      header(Integrity, IntegrityId, 3, 0x1e, 0);
      map.push_back(mapEntry(IntegrityId, 3, 0, Integrity));
    }

    for (size_t i = RootNode; i < RootNode + nodes.size(); i++)
      map.push_back(
          mapEntry(RootId + (i - RootNode), 3, options.sealed ? 8 : 0, i));

    // A later state than that of the container must not be used.
    map.push_back(mapEntry(RootId + nodes.size(), 3, 1, 1));
    writeObjectMap(VolumeMap, 0, map);

    memcpy(block(VolumeBlock) + 32, "APSB", 4);
    put64(VolumeBlock, 40, 2);
    put64(VolumeBlock, 56, options.sealed ? 0x28 : 0x01);
    put32(VolumeBlock, 116, 2);
    put32(VolumeBlock, 120, Physical | 2);
    put32(VolumeBlock, 124, Physical | 2);
    put64(VolumeBlock, 128, VolumeMap);
    put64(VolumeBlock, 136, RootId);
    put64(VolumeBlock, 184, 11);
    put64(VolumeBlock, 192, 12);
    put64(VolumeBlock, 200, 13);
    put64(VolumeBlock, 208, 14);
    put64(VolumeBlock, 216, 15);
    put64(VolumeBlock, 256, 1700000000000000000ull);
    put64(VolumeBlock, 264, 1);
    memcpy(block(VolumeBlock) + 704, "Test", 4);

    if (options.sealed) {
      put64(VolumeBlock, 1024, IntegrityId);
      put64(VolumeBlock, 1032, ExtentTree);
      put32(VolumeBlock, 1040, Physical | 2);
    }

    header(VolumeBlock, VolumeId, 3, 0x0d, 0);
  }

  void writeContainer(size_t map, size_t superblock, uint64_t transaction) {
    std::vector<Record> records;
    records.push_back(mapEntry(VolumeId, 3, 0, VolumeBlock));
    // The state of a transaction that is not in the container.
    records.push_back(mapEntry(VolumeId, 6, 0, DataBlock));
    writeObjectMap(map, 1, records);

    // The checkpoint map in front of the superblock.
    header(superblock - 1, superblock - 1, transaction, Physical | 0x0c, 0);

    memcpy(block(superblock) + 32, "NXSB", 4);
    put32(superblock, 36, BlockSize);
    put64(superblock, 40, BlockCount);
    put64(superblock, 64, 2);
    put32(superblock, 104, 4);
    put32(superblock, 108, 1);
    put64(superblock, 112, 1);
    put64(superblock, 120, 1);
    put64(superblock, 160, map);
    put32(superblock, 180, 1);
    put64(superblock, 184, VolumeId);
    header(superblock, 1, transaction, Ephemeral | 1, 0);
    hasHeader[0] = true;
  }

  Options options;
  std::vector<Child> children;
  bool hasHeader[BlockCount] = {};
  bool copySuperblock = true;
};

} // namespace apfs
} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_APFS_IMAGE_H
