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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_H

// One node of a B-tree, checked once when it is made. After that its records
// are read in place, without a check, a copy or an allocation.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

// The record types of a file-system tree, the top 4 bits of the first word of
// a key.
enum RecordType {
  RECORD_INODE = 3,
  RECORD_XATTR = 4,
  RECORD_SIBLING_LINK = 5,
  RECORD_DSTREAM_ID = 6,
  RECORD_CRYPTO_STATE = 7,
  RECORD_FILE_EXTENT = 8,
  RECORD_DIR_ENTRY = 9,
  RECORD_DIR_STATS = 10,
  RECORD_SIBLING_MAP = 12,
  RECORD_FILE_INFO = 13
};

// What the keys of a tree look like.
enum KeyFormat {
  // Two 64-bit numbers: the object maps (identifier, transaction) and the
  // extent tree of a sealed volume (stream, offset).
  KEY_PAIR,
  // The records of a file-system tree whose directory entries have a plain
  // name.
  KEY_RECORD,
  // The same with the hash of the name in front of it.
  KEY_RECORD_HASHED
};

// A key as two numbers whose order is that of the tree.
//
// For KEY_PAIR they are the two numbers of the key. For the records of a
// file system 'major' is the object identifier (60 bits) and the record type
// (4 bits, the lowest). 'minor' is the second number of the key of
// SIBLING_LINK, FILE_EXTENT (the offset) and FILE_INFO, the 22-bit hash of
// the name for KEY_RECORD_HASHED and 0 for all other records: names are not
// part of the order that is known here.
struct Key {
  Key() : major(0), minor(0) {}
  Key(uint64_t major, uint64_t minor) : major(major), minor(minor) {}

  bool operator==(const Key &other) const {
    return major == other.major && minor == other.minor;
  }
  bool operator<(const Key &other) const {
    return major != other.major ? major < other.major : minor < other.minor;
  }

  uint64_t major;
  uint64_t minor;
};

const uint64_t RecordIdMask = 0x0fffffffffffffffull;

// The key of a record of a file-system tree, for example to look for the
// first record of a type. 'id' has at most 60 bits.
inline Key makeRecordKey(uint64_t id, RecordType type, uint64_t minor = 0) {
  return Key(id << 4 | type, minor);
}

// What all nodes of a tree have in common.
struct NodeLayout {
  NodeLayout()
      : format(KEY_PAIR), keySize(0), valueSize(0), hashSize(0),
        noHeader(false) {}

  // Whether two records of the tree cannot have this key, because no name is
  // left out of it.
  bool isUnique(const Key &key) const;

  KeyFormat format;
  uint32_t keySize;   // of nodes with fixed sizes, else 0
  uint32_t valueSize; // of leaves with fixed sizes, else 0
  uint32_t hashSize;  // of the hash of a child, 0 if the tree is not hashed
  bool noHeader;
};

const size_t NodeHeaderSize = 56;
const size_t TreeInfoSize = 40; // at the end of a root node

enum NodeFlag {
  NODE_ROOT = 0x01,
  NODE_LEAF = 0x02,
  NODE_FIXED = 0x04,
  NODE_HASHED = 0x08,
  NODE_NO_HEADER = 0x10
};

class Node {
public:
  Node()
      : flags(0), nodeLevel(0), records(0), table(nullptr), keys(nullptr),
        valuesEnd(nullptr) {}

  Node(const Node &) = delete;
  Node &operator=(const Node &) = delete;

  // Takes the bytes of a whole node and checks everything that the methods
  // below rely on: the places of the keys and values, their sizes and the
  // order of the keys. The header of the object is not looked at.
  bool parse(std::vector<uint8_t> &&bytes, const NodeLayout &layout, bool root,
             std::string &error);

  uint32_t level() const { return nodeLevel; } // 0 for a leaf
  uint32_t count() const { return records; }
  size_t size() const { return bytes.size(); }

  // 'index' must be below count().
  Key key(uint32_t index) const;
  const uint8_t *keyData(uint32_t index, uint32_t &size) const;
  // The value of an index node is the number of the child (8 bytes) and its
  // hash, if the tree has hashes.
  const uint8_t *valueData(uint32_t index, uint32_t &size) const;

  // The number of keys below 'key', and of those not above it.
  uint32_t countBelow(const Key &key) const;
  uint32_t countNotAbove(const Key &key) const;

  // The hash of the whole node, if the tree is hashed.
  std::vector<uint8_t> hash;

private:
  // The keys are in the first 'keySpace' bytes behind the table, the values in
  // the last 'valueSpace' bytes of their area; the free space is between them.
  bool checkRecords(uint32_t keySpace, uint32_t valueSpace, std::string &error);

  std::vector<uint8_t> bytes;
  NodeLayout layout;
  uint32_t flags;
  uint32_t nodeLevel;
  uint32_t records;
  // Into 'bytes': the table of contents, the start of the keys and the end of
  // the values, from which their offsets are counted back.
  const uint8_t *table;
  const uint8_t *keys;
  const uint8_t *valuesEnd;
};

typedef std::shared_ptr<const Node> NodeRef;

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NODE_H
