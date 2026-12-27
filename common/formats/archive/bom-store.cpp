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

#include "common/formats/archive/bom-store.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace archive {
namespace {

const char Magic[] = "BOMStore";
const size_t MagicSize = 8;
const size_t HeaderSize = 512;
const size_t NodeHeaderSize = 12;
const size_t PairSize = 8;
const size_t PlainHeadSize = 21;
const size_t KeyedHeadSize = 29;
// The free list behind the block table: its count, always 0 here, and two
// empty pairs that always follow.
const size_t FreeListSize = 4 + 2 * 8;
// The repeated keys of a leaf follow this many zero bytes. In a branch, the
// last child is at that place.
const size_t LeafKeyGap = 4;
// A node must hold three children, so that no branch is left with one.
const uint32_t MinPageSize = 64;
const uint32_t MaxPageSize = 65536;
const size_t MaxDepth = 16;
const size_t CopySize = 1u << 20;

bool isValidPageSize(uint32_t size) {
  return size >= MinPageSize && size <= MaxPageSize;
}

int compareKeys(const uint8_t *a, size_t sizeA, const uint8_t *b,
                size_t sizeB) {
  const size_t common = std::min(sizeA, sizeB);
  const int result = common ? std::memcmp(a, b, common) : 0;
  if (result)
    return result;
  return sizeA < sizeB ? -1 : sizeA > sizeB;
}

bool isZero(const uint8_t *data, size_t size) {
  for (size_t i = 0; i < size; ++i)
    if (data[i])
      return false;
  return true;
}

} // unnamed namespace

size_t getBomNodeCapacity(uint32_t pageSize) {
  return (pageSize - NodeHeaderSize) / PairSize;
}

BomStoreWriter::BomStoreWriter(const BomStoreLayout &layout)
    : layout(layout), blocks(1), memory(HeaderSize), end(HeaderSize),
      tooLarge(false) {}

uint32_t BomStoreWriter::reserve() {
  blocks.push_back(Block());
  return static_cast<uint32_t>(blocks.size() - 1);
}

uint32_t BomStoreWriter::add(const util::Bytes &data) {
  const uint32_t number = reserve();
  set(number, data);
  return number;
}

uint32_t BomStoreWriter::add(const std::shared_ptr<const Source> &source) {
  const uint32_t number = reserve();
  set(number, source);
  return number;
}

void BomStoreWriter::set(uint32_t number, const util::Bytes &data) {
  // An empty block has the offset 0 in the table.
  if (data.empty())
    return;
  align();
  Block &block = blocks[number];
  block.offset = end;
  block.size = data.size();
  block.position = memory.size();
  util::append(memory, data);
  advance(data.size());
}

void BomStoreWriter::set(uint32_t number,
                         const std::shared_ptr<const Source> &source) {
  if (!source->size())
    return;
  align();
  Block &block = blocks[number];
  block.offset = end;
  block.size = source->size();
  block.inMemory = false;
  const External external = {memory.size(), source};
  externals.push_back(external);
  advance(block.size);
}

// The sizes of sources can be anything, so 'end' must not wrap.
void BomStoreWriter::advance(uint64_t size) {
  if (end > UINT32_MAX || size > UINT32_MAX - end)
    tooLarge = true;
  else
    end += size;
}

void BomStoreWriter::align() {
  const uint64_t aligned = util::alignUp(end, layout.alignment);
  memory.resize(memory.size() + static_cast<size_t>(aligned - end));
  end = aligned;
}

bool BomStoreWriter::getKey(uint32_t number, const uint8_t *&data,
                            size_t &size) const {
  if (!number || number >= blocks.size() || !blocks[number].size ||
      !blocks[number].inMemory)
    return false;
  data = &memory[blocks[number].position];
  size = static_cast<size_t>(blocks[number].size);
  return true;
}

// 'keyLength' is the value for the head of the tree.
bool BomStoreWriter::checkKeys(const BomTreeLayout &layout,
                               const std::vector<BomTreePair> &pairs,
                               int32_t &keyLength, std::string &error) const {
  const bool isInline = layout.keys == BOM_KEYS_INLINE;
  const uint8_t *previous = nullptr;
  size_t previousSize = 0;
  bool sameSize = !pairs.empty();

  for (size_t i = 0; i < pairs.size(); ++i) {
    bool sorted;
    if (isInline) {
      sorted = i == 0 || pairs[i - 1].key < pairs[i].key;
    } else {
      const uint8_t *key;
      size_t size;
      if (!getKey(pairs[i].key, key, size) || size > INT32_MAX) {
        error = "a key of a tree has no block";
        return false;
      }
      sorted = i == 0 || compareKeys(previous, previousSize, key, size) < 0;
      sameSize = sameSize && (i == 0 || size == previousSize);
      previous = key;
      previousSize = size;
    }
    if (!sorted) {
      error = "the keys of a tree are not sorted";
      return false;
    }
  }

  keyLength = isInline ? 0 : sameSize ? static_cast<int32_t>(previousSize) : -1;
  return true;
}

util::Bytes BomStoreWriter::makeNode(const BomTreeLayout &layout,
                                     int32_t keyLength, bool leaf,
                                     const BomTreePair *pairs, size_t keys,
                                     uint32_t next, uint32_t previous) const {
  util::Bytes bytes;
  util::appendBE16(bytes, leaf ? 1 : 0);
  util::appendBE16(bytes, static_cast<uint16_t>(keys));
  util::appendBE32(bytes, next);
  util::appendBE32(bytes, previous);
  for (size_t i = 0; i < keys; ++i) {
    util::appendBE32(bytes, pairs[i].value);
    util::appendBE32(bytes, pairs[i].key);
  }
  // A branch has one more child, without a key.
  if (!leaf)
    util::appendBE32(bytes, pairs[keys].value);

  size_t size = layout.pageSize;
  if (layout.keys == BOM_KEYS_REPEATED && keyLength > 0) {
    if (leaf)
      bytes.resize(bytes.size() + LeafKeyGap);
    for (size_t i = 0; i < keys; ++i) {
      const uint8_t *key = &memory[blocks[pairs[i].key].position];
      bytes.insert(bytes.end(), key, key + keyLength);
    }
    size += keys * static_cast<size_t>(keyLength);
  }
  bytes.resize(size);
  return bytes;
}

bool BomStoreWriter::addTree(const BomTreeLayout &layout,
                             const std::vector<BomTreePair> &pairs,
                             uint32_t &head, std::string &error) {
  if (!isValidPageSize(layout.pageSize)) {
    error = "invalid page size of a tree";
    return false;
  }
  int32_t keyLength;
  if (!checkKeys(layout, pairs, keyLength, error))
    return false;

  const size_t capacity = getBomNodeCapacity(layout.pageSize);
  size_t perLeaf = capacity;
  if (layout.keys == BOM_KEYS_REPEATED && keyLength > 0)
    perLeaf = getBomNodeCapacity(layout.pageSize - LeafKeyGap);
  if (pairs.size() > perLeaf && layout.entriesPerSplitLeaf)
    perLeaf = std::min<size_t>(perLeaf, layout.entriesPerSplitLeaf);

  // Installer Boms have the head in front of the nodes. In asset catalogs the
  // order of the numbers is that of the blocks in the file.
  const bool headFirst = layout.keys == BOM_KEYS_IN_BLOCKS;
  if (headFirst)
    head = reserve();

  const size_t leaves =
      std::max<size_t>(1, (pairs.size() + perLeaf - 1) / perLeaf);
  std::vector<uint32_t> numbers(leaves);
  for (uint32_t &number : numbers)
    number = reserve();

  // For each node of a level: the node and the last key below it.
  std::vector<BomTreePair> level;
  for (size_t i = 0; i < leaves; ++i) {
    const size_t first = i * perLeaf;
    const size_t keys = std::min(perLeaf, pairs.size() - first);
    set(numbers[i],
        makeNode(layout, keyLength, /*leaf=*/true, pairs.data() + first, keys,
                 i + 1 < leaves ? numbers[i + 1] : 0, i ? numbers[i - 1] : 0));
    const BomTreePair last = {numbers[i],
                              keys ? pairs[first + keys - 1].key : 0};
    level.push_back(last);
  }

  while (level.size() > 1) {
    std::vector<BomTreePair> above;
    for (size_t first = 0; first < level.size();) {
      size_t children = std::min(capacity, level.size() - first);
      // Leave two children for the last node.
      if (level.size() - first - children == 1)
        --children;
      const BomTreePair parent = {
          add(makeNode(layout, keyLength, /*leaf=*/false, &level[first],
                       children - 1, 0, 0)),
          level[first + children - 1].key};
      above.push_back(parent);
      first += children;
    }
    level.swap(above);
  }

  util::Bytes bytes = util::toBytes("tree");
  util::appendBE32(bytes, 1);
  util::appendBE32(bytes, level[0].value);
  util::appendBE32(bytes, layout.pageSize);
  util::appendBE32(bytes, static_cast<uint32_t>(pairs.size()));
  bytes.push_back(layout.keys == BOM_KEYS_INLINE ? 1 : 0);
  if (layout.keys != BOM_KEYS_IN_BLOCKS) {
    util::appendBE32(bytes, static_cast<uint32_t>(keyLength));
    util::appendBE32(bytes, 0);
  }
  if (!headFirst)
    head = reserve();
  set(head, bytes);
  return true;
}

bool BomStoreWriter::addVariable(const std::string &name, uint32_t block,
                                 std::string &error) {
  bool valid =
      !name.empty() && name.size() <= 255 && block && block < blocks.size();
  for (const auto &variable : variables)
    valid = valid && variable.first != name;
  if (!valid)
    error = "invalid variable of a BOMStore file: " + name;
  else
    variables.push_back(std::make_pair(name, block));
  return valid;
}

bool BomStoreWriter::write(compress::Sink &output, std::string &error) const {
  util::Bytes tail;
  tail.resize(static_cast<size_t>(util::alignUp(end, layout.alignment) - end));
  const uint64_t variablesOffset = end + tail.size();
  util::appendBE32(tail, static_cast<uint32_t>(variables.size()));
  for (const auto &variable : variables) {
    util::appendBE32(tail, variable.second);
    tail.push_back(static_cast<uint8_t>(variable.first.size()));
    util::append(tail, variable.first);
  }
  const uint64_t variablesEnd = end + tail.size();
  const uint64_t tableOffset = util::alignUp(variablesEnd, layout.alignment);
  tail.resize(static_cast<size_t>(tableOffset - end));

  const uint64_t multiple = layout.slotMultiple;
  const uint64_t slots =
      (std::max<uint64_t>(blocks.size(), layout.minimumSlots) + multiple - 1) /
      multiple * multiple;
  const uint64_t tableSize = 4 + slots * 8 + FreeListSize;
  if (tooLarge || tableOffset + tableSize > UINT32_MAX) {
    error = "the Bom would be larger than 4 GiB";
    return false;
  }

  util::appendBE32(tail, static_cast<uint32_t>(slots));
  for (const Block &block : blocks) {
    util::appendBE32(tail, static_cast<uint32_t>(block.offset));
    util::appendBE32(tail, static_cast<uint32_t>(block.size));
  }
  tail.resize(static_cast<size_t>(tableOffset - end + tableSize));

  util::Bytes header(HeaderSize);
  std::memcpy(header.data(), Magic, MagicSize);
  const uint64_t fields[] = {
      1,         blocks.size() - 1, tableOffset,
      tableSize, variablesOffset,   variablesEnd - variablesOffset};
  for (size_t i = 0; i < 6; ++i)
    util::writeBE32(&header[MagicSize + 4 * i],
                    static_cast<uint32_t>(fields[i]));

  bool written = output.write(header.data(), header.size());
  size_t position = HeaderSize;
  util::Bytes buffer;
  for (const External &external : externals) {
    written = written && output.write(memory.data() + position,
                                      external.position - position);
    position = external.position;
    const uint64_t size = external.source->size();
    for (uint64_t at = 0; written && at < size; at += buffer.size()) {
      buffer.resize(
          static_cast<size_t>(std::min<uint64_t>(CopySize, size - at)));
      if (!external.source->read(at, buffer.data(), buffer.size(), error))
        return false;
      written = output.write(buffer.data(), buffer.size());
    }
  }
  written = written &&
            output.write(memory.data() + position, memory.size() - position) &&
            output.write(tail.data(), tail.size());
  if (!written)
    error = "cannot write the output";
  return written;
}

struct BomStoreReader::Walk {
  std::set<uint32_t> visited;
  size_t maxKeyLength;
  uint32_t count;
  uint32_t previousLeaf;
  uint32_t expectedLeaf;
};

BomStoreReader::BomStoreReader(const Source &source)
    : source(source), used(0) {}

bool BomStoreReader::open(uint32_t alignment, std::string &error,
                          bool allowFreeBlocks) {
  blocks.clear();
  variables.clear();
  used = 0;

  util::Bytes header(HeaderSize);
  if (source.size() < HeaderSize) {
    error = "not a BOMStore file";
    return false;
  }
  if (!source.read(0, header.data(), header.size(), error))
    return false;
  if (std::memcmp(header.data(), Magic, MagicSize)) {
    error = "not a BOMStore file";
    return false;
  }
  if (util::readBE32(&header[8]) != 1) {
    error = "unknown version of a BOMStore file";
    return false;
  }

  const uint32_t count = util::readBE32(&header[12]);
  const uint32_t tableOffset = util::readBE32(&header[16]);
  const uint32_t tableSize = util::readBE32(&header[20]);
  const uint32_t variablesOffset = util::readBE32(&header[24]);
  const uint32_t variablesSize = util::readBE32(&header[28]);

  // Every range of the file, for the check that none overlap.
  std::vector<std::pair<uint64_t, uint64_t>> ranges;
  const auto addRange = [&](uint64_t offset, uint64_t size) {
    if (offset % alignment || offset < HeaderSize || offset > source.size() ||
        size > source.size() - offset)
      return false;
    ranges.push_back(std::make_pair(offset, size));
    return true;
  };

  if (tableSize < 4 + 8 + FreeListSize || variablesSize < 4 ||
      !addRange(tableOffset, tableSize) ||
      !addRange(variablesOffset, variablesSize)) {
    error = "the block table or the variables are outside of the file";
    return false;
  }

  util::Bytes table(tableSize);
  if (!source.read(tableOffset, table.data(), table.size(), error))
    return false;
  const uint64_t slots = util::readBE32(table.data());
  const bool wrongSize =
      allowFreeBlocks ? 4 + slots * 8 + 4 > tableSize
                      : 4 + slots * 8 + FreeListSize != tableSize;
  if (wrongSize || count >= slots) {
    error = "wrong size of the block table";
    return false;
  }
  if (!allowFreeBlocks &&
      !isZero(&table[4 + static_cast<size_t>(slots) * 8], FreeListSize)) {
    error = "the file has a list of free blocks";
    return false;
  }

  for (size_t i = 0; i < slots; ++i) {
    uint32_t offset = util::readBE32(&table[4 + 8 * i]);
    uint32_t size = util::readBE32(&table[8 + 8 * i]);
    // mkbom marks some blocks that nothing uses like this, and actool leaves
    // such entries behind for blocks that it deleted.
    if (offset == UINT32_MAX && size == UINT32_MAX &&
        (allowFreeBlocks || (i && i <= count)))
      offset = size = 0;
    if ((i == 0 || i > count) && (offset || size)) {
      error = "an unused entry of the block table is not empty";
      return false;
    }
    if (size && !addRange(offset, size)) {
      error = "block " + std::to_string(i) +
              " is outside of the file or not "
              "aligned";
      return false;
    }
    if (i <= count)
      blocks.push_back(std::make_pair(offset, size));
  }

  std::sort(ranges.begin(), ranges.end());
  for (size_t i = 1; i < ranges.size(); ++i)
    if (ranges[i - 1].first + ranges[i - 1].second > ranges[i].first) {
      error = "blocks overlap";
      return false;
    }

  used = count;
  return readVariables(variablesOffset, variablesSize, error);
}

bool BomStoreReader::readVariables(uint32_t offset, uint32_t length,
                                   std::string &error) {
  util::Bytes data(length);
  if (!source.read(offset, data.data(), data.size(), error))
    return false;

  std::set<std::string> names;
  size_t at = 4;
  for (uint32_t left = util::readBE32(data.data()); left; --left) {
    if (data.size() - at < 5 || data.size() - at - 5 < data[at + 4]) {
      error = "the variables are cut off";
      return false;
    }
    const uint32_t block = util::readBE32(&data[at]);
    const size_t size = data[at + 4];
    at += 5;
    const std::string name(data.begin() + at, data.begin() + at + size);
    at += size;
    if (!block || block > used || name.empty() || !names.insert(name).second) {
      error = "a variable has no block or no name of its own";
      return false;
    }
    variables.push_back(std::make_pair(name, block));
  }
  if (at != data.size()) {
    error = "wrong size of the variables";
    return false;
  }
  return true;
}

uint32_t BomStoreReader::getBlockCount() const { return used; }

bool BomStoreReader::getBlockSize(uint32_t number, uint32_t &size,
                                  std::string &error) const {
  if (!number || number > used) {
    error = "there is no block " + std::to_string(number);
    return false;
  }
  size = blocks[number].second;
  return true;
}

bool BomStoreReader::readBlock(uint32_t number, util::Bytes &data,
                               std::string &error) const {
  uint32_t size;
  if (!getBlockSize(number, size, error))
    return false;
  data.resize(size);
  return !size || source.read(blocks[number].first, data.data(), size, error);
}

const std::vector<std::pair<std::string, uint32_t>> &
BomStoreReader::getVariables() const {
  return variables;
}

uint32_t BomStoreReader::findVariable(const std::string &name) const {
  for (const auto &variable : variables)
    if (variable.first == name)
      return variable.second;
  return 0;
}

bool BomStoreReader::readTree(uint32_t head, size_t maxKeyLength, BomTree &tree,
                              std::string &error) const {
  tree = BomTree();
  uint32_t size;
  if (!getBlockSize(head, size, error))
    return false;
  if (size != PlainHeadSize && size != KeyedHeadSize) {
    error = "wrong size of the head of a tree";
    return false;
  }
  util::Bytes bytes;
  if (!readBlock(head, bytes, error))
    return false;
  if (std::memcmp(bytes.data(), "tree", 4) || util::readBE32(&bytes[4]) != 1) {
    error = "wrong head of a tree";
    return false;
  }
  tree.pageSize = util::readBE32(&bytes[12]);
  tree.inlineKeys = bytes[20] == 1;
  tree.keyedHead = size == KeyedHeadSize;
  tree.keyLength = size == KeyedHeadSize
                       ? static_cast<int32_t>(util::readBE32(&bytes[21]))
                       : -1;
  const bool validLength =
      tree.inlineKeys
          ? size == KeyedHeadSize && tree.keyLength == 0
          : tree.keyLength == -1 ||
                (tree.keyLength > 0 &&
                 static_cast<size_t>(tree.keyLength) <= maxKeyLength);
  if (!isValidPageSize(tree.pageSize) || bytes[20] > 1 || !validLength ||
      (size == KeyedHeadSize && util::readBE32(&bytes[25]))) {
    error = "wrong layout of a tree";
    return false;
  }

  Walk state = {std::set<uint32_t>(), maxKeyLength, util::readBE32(&bytes[16]),
                0, 0};
  if (!walk(util::readBE32(&bytes[8]), 1, state, tree, error))
    return false;
  if (state.expectedLeaf) {
    error = "the last leaf of a tree has a next one";
    return false;
  }
  if (tree.entries.size() != state.count) {
    error = "wrong number of entries in a tree";
    return false;
  }
  return true;
}

bool BomStoreReader::walk(uint32_t number, size_t depth, Walk &state,
                          BomTree &tree, std::string &error) const {
  if (depth > MaxDepth) {
    error = "a tree is too deep";
    return false;
  }
  if (!state.visited.insert(number).second) {
    error = "a node of a tree is used twice";
    return false;
  }

  uint32_t size;
  if (!getBlockSize(number, size, error))
    return false;
  const uint64_t repeated =
      tree.keyLength > 0 ? static_cast<uint64_t>(tree.keyLength) : 0;
  const size_t capacity = getBomNodeCapacity(tree.pageSize);
  if (size < tree.pageSize || size > tree.pageSize + capacity * repeated) {
    error = "wrong size of a node of a tree";
    return false;
  }
  util::Bytes bytes;
  if (!readBlock(number, bytes, error))
    return false;

  const uint16_t kind = util::readBE16(&bytes[0]);
  const size_t keys = util::readBE16(&bytes[2]);
  const uint32_t next = util::readBE32(&bytes[4]);
  const uint32_t previous = util::readBE32(&bytes[8]);
  const bool leaf = kind == 1;
  // A branch needs room for its last child.
  const size_t entriesEnd = NodeHeaderSize + PairSize * keys + (leaf ? 0 : 4);
  if (kind > 1 || entriesEnd > tree.pageSize ||
      (!keys && (!leaf || depth > 1))) {
    error = "wrong number of keys in a node of a tree";
    return false;
  }
  if (size != tree.pageSize + keys * repeated) {
    error = "wrong size of a node of a tree";
    return false;
  }
  size_t at = entriesEnd;
  if (repeated) {
    if (leaf)
      at += LeafKeyGap;
    if (at > tree.pageSize || !isZero(&bytes[entriesEnd], at - entriesEnd)) {
      error = "wrong number of keys in a node of a tree";
      return false;
    }
  }

  if (leaf) {
    if (tree.depth && tree.depth != depth) {
      error = "the leaves of a tree have different depths";
      return false;
    }
    if ((state.previousLeaf && state.expectedLeaf != number) ||
        previous != state.previousLeaf) {
      error = "the leaves of a tree are not linked in their order";
      return false;
    }
    tree.depth = depth;
    state.previousLeaf = number;
    state.expectedLeaf = next;
  } else if (next || previous) {
    error = "a branch of a tree has a link";
    return false;
  }

  for (size_t i = 0; i < keys; ++i) {
    const uint32_t value = util::readBE32(&bytes[NodeHeaderSize + 8 * i]);
    const uint32_t key = util::readBE32(&bytes[NodeHeaderSize + 8 * i + 4]);

    if (!leaf) {
      if (!walk(value, depth + 1, state, tree, error))
        return false;
      if (tree.entries.back().number != key) {
        error = "a branch of a tree does not have the last key of its child";
        return false;
      }
    } else {
      BomTreeEntry entry = {util::Bytes(), key, value};
      uint32_t keySize = 0;
      if (tree.entries.size() == state.count) {
        error = "wrong number of entries in a tree";
        return false;
      }
      if (!value || value > used) {
        error = "an entry of a tree has no block";
        return false;
      }
      if (!tree.inlineKeys) {
        if (!getBlockSize(key, keySize, error))
          return false;
        if (!keySize || keySize > state.maxKeyLength ||
            (repeated && keySize != repeated)) {
          error = "wrong size of a key of a tree";
          return false;
        }
        if (!readBlock(key, entry.key, error))
          return false;
      }
      if (!tree.entries.empty()) {
        const BomTreeEntry &last = tree.entries.back();
        const bool sorted =
            tree.inlineKeys
                ? last.number < key
                : compareKeys(last.key.data(), last.key.size(),
                              entry.key.data(), entry.key.size()) < 0;
        if (!sorted) {
          error = "the keys of a tree are not sorted";
          return false;
        }
      }
      tree.entries.push_back(entry);
    }

    if (repeated) {
      const size_t length = static_cast<size_t>(repeated);
      if (std::memcmp(&bytes[at], tree.entries.back().key.data(), length)) {
        error = "a repeated key of a tree is wrong";
        return false;
      }
      at += length;
    }
  }

  if (!isZero(bytes.data() + at, bytes.size() - at)) {
    error = "a node of a tree has data after its keys";
    return false;
  }

  return leaf || walk(util::readBE32(&bytes[entriesEnd - 4]), depth + 1, state,
                      tree, error);
}

} // namespace archive
