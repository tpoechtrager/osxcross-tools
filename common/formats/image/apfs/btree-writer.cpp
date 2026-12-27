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

#include "common/formats/image/apfs/btree-writer.h"

#include <algorithm>

namespace image {
namespace apfs {

namespace {

// The value of an index record is the identifier of the child.
const uint32_t ChildSize = 8;

// The least size of a table of contents, and the multiple that the tables of
// newfs_apfs have.
const size_t TableUnit = 64;

size_t roundUp(size_t size, size_t unit) {
  return (size + unit - 1) / unit * unit;
}

// The key and value bytes that a node with variable sizes and a single record
// can hold.
const size_t MaxRecordBytes = WriterBlockSize - NodeHeaderSize - TableUnit;

// The size of the table of contents of the nodes with fixed sizes, which is
// that of a root node.
size_t getFixedTableSize(uint32_t keySize, uint32_t valueSize) {
  const size_t records = (WriterBlockSize - NodeHeaderSize - TreeInfoSize) /
                         (keySize + valueSize + 4);
  return roundUp(records * 4, TableUnit);
}

// Whether nodes of fixed sizes can hold one record in a leaf, also a root, and
// two in an index node, so that the levels above the leaves get smaller.
bool fitsFixedSizes(uint64_t keySize, uint64_t valueSize) {
  const uint64_t space = WriterBlockSize - NodeHeaderSize - TreeInfoSize;
  return keySize + valueSize + TableUnit <= space &&
         2 * (keySize + ChildSize) + TableUnit <= space;
}

// Whether 'count' records with 'bytes' of keys and values fit into a node.
bool fits(const BTreeKind &kind, uint32_t level, size_t count, size_t bytes,
          bool root) {
  const size_t space = WriterBlockSize - NodeHeaderSize -
                       (root ? TreeInfoSize : 0);

  if (kind.keySize != 0) {
    const size_t table = getFixedTableSize(
        kind.keySize, level == 0 ? kind.valueSize : ChildSize);
    return count * 4 <= table && bytes <= space - table;
  }

  const size_t table = roundUp(std::max<size_t>(count, 1) * 8, TableUnit);
  return table <= space && bytes <= space - table;
}

} // unnamed namespace

bool BTreeWriter::add(std::vector<uint8_t> key, std::vector<uint8_t> value,
                      std::string &error) {
  if (kind.keySize != 0) {
    if (!fitsFixedSizes(kind.keySize, kind.valueSize)) {
      error = "the records of a B-tree are too large for its nodes";
      return false;
    }

    if (key.size() != kind.keySize || value.size() != kind.valueSize) {
      error = "a record of a B-tree does not have the size of the tree";
      return false;
    }
  } else if (key.size() + value.size() > MaxRecordBytes ||
             key.size() + ChildSize > MaxRecordBytes / 2) {
    // An index node needs room for two keys, or the levels above the leaves
    // would not get smaller.
    error = "a record is too large for a B-tree node";
    return false;
  }

  records.push_back(Record{std::move(key), std::move(value)});
  return true;
}

void BTreeWriter::pack() {
  levels.clear();
  // The first record below each item of the level, which is a record on the
  // leaf level and a node of the level below on the others.
  std::vector<size_t> first(records.size());

  for (size_t i = 0; i < first.size(); ++i)
    first[i] = i;

  for (uint32_t level = 0;; ++level) {
    const size_t count = first.size();
    const auto getBytes = [&](size_t item) {
      const Record &record = records[first[item]];
      return record.key.size() +
             (level == 0 ? record.value.size() : size_t(ChildSize));
    };
    size_t total = 0;

    for (size_t i = 0; i < count; ++i)
      total += getBytes(i);

    if (fits(kind, level, count, total, /*root=*/true)) {
      levels.push_back(std::vector<uint32_t>(1, static_cast<uint32_t>(count)));
      return;
    }

    std::vector<uint32_t> nodes;
    std::vector<size_t> above;
    uint32_t inNode = 0;
    size_t bytes = 0;

    for (size_t i = 0; i < count; ++i) {
      const size_t size = getBytes(i);

      if (inNode != 0 &&
          !fits(kind, level, inNode + 1, bytes + size, /*root=*/false)) {
        nodes.push_back(inNode);
        inNode = 0;
        bytes = 0;
      }

      if (inNode == 0)
        above.push_back(first[i]);

      ++inNode;
      bytes += size;
    }

    nodes.push_back(inNode);

    // Records that fit into one node, but not into a root: two halves, so
    // that the root does not have a single child.
    if (nodes.size() == 1 && inNode > 1) {
      nodes[0] = inNode - inNode / 2;
      nodes.push_back(inNode / 2);
      above.push_back(first[nodes[0]]);
    }

    levels.push_back(std::move(nodes));
    first = std::move(above);
  }
}

size_t BTreeWriter::nodeCount() const {
  size_t count = 0;

  for (const std::vector<uint32_t> &level : levels)
    count += level.size();

  return count;
}

void BTreeWriter::build(const std::vector<uint64_t> &ids,
                        std::vector<std::vector<uint8_t> > &nodes) const {
  const size_t total = nodeCount();
  nodes.assign(total, std::vector<uint8_t>(WriterBlockSize));
  size_t longestKey = kind.keySize;
  size_t longestValue = kind.valueSize;

  for (const Record &record : records) {
    longestKey = std::max(longestKey, record.key.size());
    longestValue = std::max(longestValue, record.value.size());
  }

  // As in pack(), of the level that is written; and the index of its first
  // node in 'ids', which have the levels from the root down.
  std::vector<size_t> first(records.size());

  for (size_t i = 0; i < first.size(); ++i)
    first[i] = i;

  size_t position = total;
  size_t children = 0;

  for (uint32_t level = 0; level < levels.size(); ++level) {
    const std::vector<uint32_t> &counts = levels[level];
    const bool root = level + 1 == levels.size();
    position -= counts.size();
    std::vector<size_t> above;
    size_t item = 0;

    for (size_t i = 0; i < counts.size(); ++i) {
      const uint32_t count = counts[i];
      std::vector<uint8_t> &node = nodes[position + i];
      uint8_t *data = node.data();
      const bool fixed = kind.keySize != 0;
      const size_t table =
          fixed ? getFixedTableSize(kind.keySize,
                                    level == 0 ? kind.valueSize : ChildSize)
                : roundUp(std::max<size_t>(count, 1) * 8, TableUnit);
      const size_t keys = NodeHeaderSize + table;
      const size_t valuesEnd =
          WriterBlockSize - (root ? TreeInfoSize : 0);
      size_t keyBytes = 0;
      size_t valueBytes = 0;

      if (count != 0)
        above.push_back(first[item]);

      for (uint32_t j = 0; j < count; ++j, ++item) {
        const Record &record = records[first[item]];
        uint8_t child[ChildSize];
        const uint8_t *value = record.value.data();
        size_t valueSize = record.value.size();

        if (level != 0) {
          util::writeLE64(child, ids[children + item]);
          value = child;
          valueSize = ChildSize;
        }

        std::copy(record.key.begin(), record.key.end(),
                  data + keys + keyBytes);
        valueBytes += valueSize;
        std::copy(value, value + valueSize, data + valuesEnd - valueBytes);
        uint8_t *entry = data + NodeHeaderSize + j * (fixed ? 4 : 8);
        util::writeLE16(entry, static_cast<uint16_t>(keyBytes));

        if (fixed) {
          util::writeLE16(entry + 2, static_cast<uint16_t>(valueBytes));
        } else {
          util::writeLE16(entry + 2,
                          static_cast<uint16_t>(record.key.size()));
          util::writeLE16(entry + 4, static_cast<uint16_t>(valueBytes));
          util::writeLE16(entry + 6, static_cast<uint16_t>(valueSize));
        }

        keyBytes += record.key.size();
      }

      const uint32_t flags = (root ? NODE_ROOT : 0) |
                             (level == 0 ? NODE_LEAF : 0) |
                             (fixed ? NODE_FIXED : 0);
      util::writeLE16(data + 32, static_cast<uint16_t>(flags));
      util::writeLE16(data + 34, static_cast<uint16_t>(level));
      util::writeLE32(data + 36, count);
      util::writeLE16(data + 42, static_cast<uint16_t>(table));
      // The free space between the keys and the values, and no free lists.
      util::writeLE16(data + 44, static_cast<uint16_t>(keyBytes));
      util::writeLE16(data + 46, static_cast<uint16_t>(valuesEnd - valueBytes -
                                                       keys - keyBytes));
      util::writeLE16(data + 48, 0xffff);
      util::writeLE16(data + 52, 0xffff);

      if (root) {
        uint8_t *info = data + valuesEnd;
        util::writeLE32(info, kind.flags);
        util::writeLE32(info + 4, WriterBlockSize);
        util::writeLE32(info + 8, kind.keySize);
        util::writeLE32(info + 12, kind.valueSize);
        util::writeLE32(info + 16, static_cast<uint32_t>(longestKey));
        util::writeLE32(info + 20, static_cast<uint32_t>(longestValue));
        util::writeLE64(info + 24, records.size());
        util::writeLE64(info + 32, total);
      }

      finishObject(data, node.size(), ids[position + i],
                   (root ? OBJECT_BTREE : OBJECT_BTREE_NODE) | kind.storage,
                   kind.subtype);
    }

    children = position;
    first = std::move(above);
  }
}

} // namespace apfs
} // namespace image
