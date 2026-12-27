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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_WRITER_H

// Writes a B-tree of APFS from its records. The records are added in the order
// of the tree and packed into as few nodes as fit. nodeCount() is known after
// pack(), before the identifiers or blocks of the nodes are chosen. All nodes
// have WriterBlockSize bytes.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/image/apfs/format.h"
#include "common/formats/image/apfs/node.h"

namespace image {
namespace apfs {

// The values of bt_flags that the trees of a new volume have.
enum TreeFlag {
  TREE_UINT64_KEYS = 0x01,
  TREE_SEQUENTIAL_INSERT = 0x02,
  TREE_ALLOW_GHOSTS = 0x04,
  TREE_EPHEMERAL = 0x08,
  TREE_PHYSICAL = 0x10,
  TREE_UNALIGNED = 0x40
};

// What the nodes of one tree have in common.
struct BTreeKind {
  BTreeKind(uint32_t storage, uint32_t subtype, uint32_t flags,
            uint32_t keySize = 0, uint32_t valueSize = 0)
      : storage(storage), subtype(subtype), flags(flags), keySize(keySize),
        valueSize(valueSize) {}

  uint32_t storage; // StorageVirtual, StoragePhysical or StorageEphemeral
  uint32_t subtype; // of the object headers
  uint32_t flags;   // bt_flags of the root
  // The size of every key and of every value of a leaf, or both 0.
  uint32_t keySize;
  uint32_t valueSize;
};

inline BTreeKind getFsTreeKind() {
  return BTreeKind(StorageVirtual, OBJECT_FS_TREE,
                   TREE_SEQUENTIAL_INSERT | TREE_UNALIGNED);
}

inline BTreeKind getObjectMapKind() {
  return BTreeKind(StoragePhysical, OBJECT_MAP,
                   TREE_PHYSICAL | TREE_SEQUENTIAL_INSERT, 16, 16);
}

inline BTreeKind getExtentReferenceTreeKind() {
  return BTreeKind(StoragePhysical, OBJECT_EXTENT_REFERENCE_TREE,
                   TREE_UNALIGNED | TREE_PHYSICAL | TREE_SEQUENTIAL_INSERT);
}

inline BTreeKind getSnapshotMetadataTreeKind() {
  return BTreeKind(StoragePhysical, OBJECT_SNAPSHOT_METADATA_TREE,
                   TREE_UNALIGNED | TREE_PHYSICAL | TREE_SEQUENTIAL_INSERT);
}

// The keys are a transaction and a block, the values a number of blocks.
inline BTreeKind getFreeQueueKind() {
  return BTreeKind(StorageEphemeral, OBJECT_FREE_QUEUE,
                   TREE_EPHEMERAL | TREE_ALLOW_GHOSTS |
                       TREE_SEQUENTIAL_INSERT,
                   16, 8);
}

class BTreeWriter {
public:
  explicit BTreeWriter(const BTreeKind &kind) : kind(kind) {}

  // Appends a record, which must be after the ones before it in the order of
  // the tree (not checked). Fails if its size does not fit the kind, or if it
  // is too large for two records like it to share a node. Call it before
  // pack().
  bool add(std::vector<uint8_t> key, std::vector<uint8_t> value,
           std::string &error);

  // Divides the records into the nodes of the levels. Without records the tree
  // is one empty leaf.
  void pack();

  // After pack().
  size_t nodeCount() const;
  uint64_t recordCount() const { return records.size(); }

  // Makes the nodes, after pack(). 'ids' has nodeCount() identifiers, those of
  // the root first, then those of the level below it from left to right and so
  // on down to the leaves. They are the block numbers of a physical tree.
  // nodes[i] is the node with ids[i].
  void build(const std::vector<uint64_t> &ids,
             std::vector<std::vector<uint8_t> > &nodes) const;

private:
  struct Record {
    std::vector<uint8_t> key;
    std::vector<uint8_t> value;
  };

  BTreeKind kind;
  std::vector<Record> records;
  // For each level from the leaves up: the number of records of each node. The
  // records of an index level are the nodes of the level below it.
  std::vector<std::vector<uint32_t> > levels;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_BTREE_WRITER_H
