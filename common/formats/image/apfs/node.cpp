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

#include "common/formats/image/apfs/node.h"

namespace image {
namespace apfs {

namespace {

const uint32_t KnownFlags =
    NODE_ROOT | NODE_LEAF | NODE_FIXED | NODE_HASHED | NODE_NO_HEADER;

// The offset of a value that does not exist (a "ghost").
const uint32_t InvalidOffset = 0xffff;

// The least size of the key of a record: its number and type, and what the
// order of the keys uses.
uint32_t minKeySize(KeyFormat format, uint32_t type) {
  switch (type) {
  case RECORD_SIBLING_LINK:
  case RECORD_FILE_EXTENT:
  case RECORD_FILE_INFO:
    return 16;
  case RECORD_XATTR:
    return 10;
  case RECORD_DIR_ENTRY:
    return format == KEY_RECORD_HASHED ? 12 : 10;
  default:
    return 8;
  }
}

} // unnamed namespace

bool NodeLayout::isUnique(const Key &key) const {
  if (format == KEY_PAIR)
    return true;

  switch (key.major & 15) {
  case RECORD_INODE:
  case RECORD_SIBLING_LINK:
  case RECORD_DSTREAM_ID:
  case RECORD_CRYPTO_STATE:
  case RECORD_FILE_EXTENT:
  case RECORD_DIR_STATS:
  case RECORD_SIBLING_MAP:
  case RECORD_FILE_INFO:
    return true;
  default:
    return false;
  }
}

bool Node::parse(std::vector<uint8_t> &&bytes, const NodeLayout &layout,
                 bool root, std::string &error) {
  this->bytes = std::move(bytes);
  this->layout = layout;
  const uint8_t *data = this->bytes.data();
  const size_t size = this->bytes.size();

  if (size < NodeHeaderSize + TreeInfoSize) {
    error = "the node is too small";
    return false;
  }

  flags = util::readLE16(data + 32);
  nodeLevel = util::readLE16(data + 34);
  records = util::readLE32(data + 36);
  const uint32_t tableStart = util::readLE16(data + 40);
  const uint32_t tableSize = util::readLE16(data + 42);
  const uint32_t freeStart = util::readLE16(data + 44);
  const uint32_t freeSize = util::readLE16(data + 46);

  if ((flags & ~KnownFlags) != 0) {
    error = "unknown flags of a node";
    return false;
  }

  if (((flags & NODE_ROOT) != 0) != root ||
      ((flags & NODE_LEAF) != 0) != (nodeLevel == 0) ||
      ((flags & NODE_NO_HEADER) != 0) != layout.noHeader ||
      ((flags & NODE_HASHED) != 0) != (layout.hashSize != 0)) {
    error = "the flags of a node do not match the tree";
    return false;
  }

  if ((flags & NODE_FIXED) != 0 &&
      (layout.keySize == 0 || (nodeLevel == 0 && layout.valueSize == 0))) {
    error = "a node with fixed sizes in a tree without them";
    return false;
  }

  // Only a tree without any records has a node without records.
  if (records == 0 && !(root && nodeLevel == 0)) {
    error = "a node without records";
    return false;
  }

  const size_t valuesEndOffset = size - (root ? TreeInfoSize : 0);
  const size_t keyArea = NodeHeaderSize + tableStart + tableSize;
  const uint32_t entrySize = (flags & NODE_FIXED) != 0 ? 4 : 8;

  if (keyArea > valuesEndOffset || records > tableSize / entrySize ||
      freeStart + freeSize > valuesEndOffset - keyArea) {
    error = "the areas of a node are outside of it";
    return false;
  }

  table = data + NodeHeaderSize + tableStart;
  keys = data + keyArea;
  valuesEnd = data + valuesEndOffset;
  const uint32_t space = static_cast<uint32_t>(valuesEndOffset - keyArea);
  return checkRecords(freeStart, space - freeStart - freeSize, error);
}

bool Node::checkRecords(uint32_t keySpace, uint32_t valueSpace,
                        std::string &error) {
  const bool fixed = (flags & NODE_FIXED) != 0;
  const uint32_t childSize = 8 + layout.hashSize;
  Key previous;

  for (uint32_t i = 0; i < records; i++) {
    const uint8_t *entry = table + i * (fixed ? 4 : 8);
    const uint32_t keyOffset = util::readLE16(entry);
    const uint32_t valueOffset = util::readLE16(entry + (fixed ? 2 : 4));

    // None of the trees that are read allows a key without a value.
    if (valueOffset == InvalidOffset) {
      error = "a record without a value";
      return false;
    }

    const uint32_t keySize = fixed ? layout.keySize : util::readLE16(entry + 2);
    const uint32_t valueSize = !fixed           ? util::readLE16(entry + 6)
                               : nodeLevel != 0 ? childSize
                                                : layout.valueSize;

    if (keyOffset > keySpace || keySize > keySpace - keyOffset ||
        valueOffset > valueSpace || valueSize > valueOffset) {
      error = "a record is outside of its node";
      return false;
    }

    const bool validKey =
        layout.format == KEY_PAIR
            ? keySize == 16
            : keySize >= 8 && keySize >= minKeySize(layout.format,
                                                    keys[keyOffset + 7] >> 4);

    if (!validKey || (nodeLevel != 0 && valueSize != childSize)) {
      error = "a record has the wrong size";
      return false;
    }

    const Key current = key(i);

    if (i > 0 && (current < previous ||
                  (current == previous && layout.isUnique(current)))) {
      error = "the keys of a node are not in order";
      return false;
    }

    previous = current;
  }

  return true;
}

Key Node::key(uint32_t index) const {
  const uint8_t *entry = table + index * ((flags & NODE_FIXED) != 0 ? 4 : 8);
  const uint8_t *data = keys + util::readLE16(entry);
  const uint64_t first = util::readLE64(data);

  if (layout.format == KEY_PAIR)
    return Key(first, util::readLE64(data + 8));

  const uint32_t type = static_cast<uint32_t>(first >> 60);
  Key key(first << 4 | type, 0);

  switch (type) {
  case RECORD_SIBLING_LINK:
  case RECORD_FILE_EXTENT:
  case RECORD_FILE_INFO:
    key.minor = util::readLE64(data + 8);
    break;
  case RECORD_DIR_ENTRY:
    // The lower 10 bits are the length of the name.
    if (layout.format == KEY_RECORD_HASHED)
      key.minor = util::readLE32(data + 8) >> 10;

    break;
  default:
    break;
  }

  return key;
}

const uint8_t *Node::keyData(uint32_t index, uint32_t &size) const {
  const bool fixed = (flags & NODE_FIXED) != 0;
  const uint8_t *entry = table + index * (fixed ? 4 : 8);
  size = fixed ? layout.keySize : util::readLE16(entry + 2);
  return keys + util::readLE16(entry);
}

const uint8_t *Node::valueData(uint32_t index, uint32_t &size) const {
  if ((flags & NODE_FIXED) != 0) {
    size = nodeLevel != 0 ? 8 + layout.hashSize : layout.valueSize;
    return valuesEnd - util::readLE16(table + index * 4 + 2);
  }

  const uint8_t *entry = table + index * 8;
  size = util::readLE16(entry + 6);
  return valuesEnd - util::readLE16(entry + 4);
}

uint32_t Node::countBelow(const Key &key) const {
  uint32_t low = 0;
  uint32_t high = records;

  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;

    if (this->key(middle) < key)
      low = middle + 1;
    else
      high = middle;
  }

  return low;
}

uint32_t Node::countNotAbove(const Key &key) const {
  uint32_t low = 0;
  uint32_t high = records;

  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;

    if (key < this->key(middle))
      high = middle;
    else
      low = middle + 1;
  }

  return low;
}

} // namespace apfs
} // namespace image
