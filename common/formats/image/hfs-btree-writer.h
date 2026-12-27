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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFS_BTREE_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFS_BTREE_WRITER_H

// Builds one of the B-trees of an HFS+ volume (TN1150, "B-Trees") from
// records that come in the order of their keys. The records stay in memory;
// the nodes are made when they are read.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {

// The attributes of the header record.
const uint32_t HfsTreeBigKeys = 2;
const uint32_t HfsTreeVariableIndexKeys = 4;

class HfsBTreeWriter : public archive::Source {
public:
  // 'maxKeyLength' is the longest key without its length field. 'attributes'
  // and 'keyCompare' go into the header record. Without
  // HfsTreeVariableIndexKeys the keys of index records are padded to
  // 'maxKeyLength'.
  HfsBTreeWriter(uint32_t nodeSize, uint32_t maxKeyLength,
                 uint32_t attributes, uint8_t keyCompare);

  // Adds a record after the ones before it: the key without its length field
  // and the data. Fails for a key that is too long and for a record that
  // does not fit into a node.
  bool add(const std::vector<uint8_t> &key, const std::vector<uint8_t> &data,
           std::string &error);

  // The number of records that have been added.
  size_t getRecordCount() const { return offsets.size() - 1; }

  // The data of the record of the given number, counted from 0, so that
  // values that are known later can be filled in before the tree is read. The
  // pointer is valid until the next add().
  uint8_t *getData(size_t record);

  // The bytes of the records as they are stored in the nodes.
  uint64_t getRecordBytes() const { return records.size(); }

  // Lays out the nodes. No records can be added afterwards.
  bool finish(std::string &error);

  // The size of the tree file: a multiple of 64 KiB with a few free nodes.
  uint64_t size() const override;

  // Only after finish().
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  // A leaf or index node: 'count' records from 'first', which are the records
  // of the leaves or the nodes of the level below.
  struct Node {
    size_t first;
    size_t count;
    size_t keyRecord; // the leaf record whose key is the first one
    uint32_t forward;
    uint32_t backward;
    uint8_t height; // 1 for a leaf
  };

  size_t getKeyLength(size_t record) const;
  size_t getIndexRecordSize(size_t keyRecord) const;
  bool layoutLevel(size_t below, size_t count, uint8_t height,
                   std::string &error);
  void buildNode(uint64_t number, std::vector<uint8_t> &node) const;
  void buildHeader(std::vector<uint8_t> &node) const;
  void buildMap(uint64_t first, size_t bytes, uint8_t *map) const;

  uint32_t nodeSize;
  uint32_t maxKeyLength;
  uint32_t attributes;
  uint8_t keyCompare;

  // The records as they are stored in the nodes, one after the other.
  std::vector<uint8_t> records;
  std::vector<uint64_t> offsets; // of each record, and the end

  std::vector<Node> nodes; // the node of number 'n' is nodes[n - 1]
  uint32_t depth;
  uint32_t root;
  uint32_t lastLeaf;
  uint32_t mapNodes;
  uint32_t totalNodes;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFS_BTREE_WRITER_H
