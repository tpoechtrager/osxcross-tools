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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_STORE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_STORE_H

// The container "BOMStore" of the Bom files of installer packages (bom.h) and
// of compiled asset catalogs (Assets.car): numbered blocks, variables that
// name some of them, and search trees made of blocks. All integers of the
// container are big-endian.
//
// The two users write it differently. The layouts below say how; the values
// for asset catalogs were measured with the files of actool of Xcode 27.3.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

struct BomStoreLayout {
  uint32_t alignment; // of the blocks, the variables and the block table
  // The number of entries of the block table is at least 'minimumSlots' and a
  // multiple of 'slotMultiple'.
  uint32_t minimumSlots;
  uint32_t slotMultiple;
};

enum BomTreeKeys {
  // An entry has the number of the block of its key. The head of the tree has
  // 21 bytes.
  BOM_KEYS_IN_BLOCKS,
  // Like BOM_KEYS_IN_BLOCKS, but the head has 29 bytes with the length of the
  // keys. If all keys have the same length, each node also has the bytes of
  // its keys after its entries, and its block is larger than a page by the
  // size of these keys.
  BOM_KEYS_REPEATED,
  // The keys are 32-bit numbers in the entries. The head has 29 bytes.
  BOM_KEYS_INLINE
};

struct BomTreeLayout {
  uint32_t pageSize; // 64 to 65536, without the repeated keys
  BomTreeKeys keys;
  // The entries of each leaf of a tree that needs more than one; 0 for as many
  // as a page holds. Other nodes are always filled.
  uint32_t entriesPerSplitLeaf;
};

// The number of entries that a node of a page of this size can hold. A leaf
// with repeated keys can hold one less.
size_t getBomNodeCapacity(uint32_t pageSize);

struct BomTreePair {
  uint32_t value; // block
  uint32_t key;   // block, or the key itself with BOM_KEYS_INLINE
};

class BomStoreWriter {
public:
  explicit BomStoreWriter(const BomStoreLayout &layout);

  // The blocks are numbered from 1 in the order of these calls. A block that
  // was reserved and not set is empty.
  uint32_t reserve();
  uint32_t add(const util::Bytes &data);
  uint32_t add(const std::shared_ptr<const Source> &source);

  // The file has the blocks in the order of the calls that set them. A block
  // can be set once. The bytes of a source are read by write().
  void set(uint32_t number, const util::Bytes &data);
  void set(uint32_t number, const std::shared_ptr<const Source> &source);

  // Adds a tree of 'pairs', which must be sorted by their keys (as bytes or
  // numbers) without equal ones. 'head' is the block of its head.
  bool addTree(const BomTreeLayout &layout,
               const std::vector<BomTreePair> &pairs, uint32_t &head,
               std::string &error);

  // The name has 1 to 255 bytes and must be new.
  bool addVariable(const std::string &name, uint32_t block, std::string &error);

  // Writes the whole file. Fails if it would have 4 GiB or more, before
  // anything is written.
  bool write(compress::Sink &output, std::string &error) const;

private:
  struct Block {
    Block() : offset(0), size(0), position(0), inMemory(true) {}

    uint64_t offset; // in the file
    uint64_t size;
    size_t position; // in 'memory'
    bool inMemory;
  };

  // A source goes into the file after the first 'position' bytes of 'memory'.
  struct External {
    size_t position;
    std::shared_ptr<const Source> source;
  };

  void align();
  void advance(uint64_t size);
  bool getKey(uint32_t number, const uint8_t *&data, size_t &size) const;
  bool checkKeys(const BomTreeLayout &layout,
                 const std::vector<BomTreePair> &pairs, int32_t &keyLength,
                 std::string &error) const;
  util::Bytes makeNode(const BomTreeLayout &layout, int32_t keyLength,
                       bool leaf, const BomTreePair *pairs, size_t keys,
                       uint32_t next, uint32_t previous) const;

  BomStoreLayout layout;
  std::vector<Block> blocks;
  util::Bytes memory; // the blocks that are not external, with the padding
  std::vector<External> externals;
  uint64_t end; // of the file so far, without what made it too large
  bool tooLarge;
  std::vector<std::pair<std::string, uint32_t>> variables;
};

struct BomTreeEntry {
  util::Bytes key; // empty for inline keys
  uint32_t number; // the inline key, or the block of the key
  uint32_t value;  // block
};

struct BomTree {
  uint32_t pageSize;
  bool inlineKeys;
  bool keyedHead;    // the head has 29 bytes, with the length of the keys
  int32_t keyLength; // -1 if the keys are not repeated, 0 for inline keys
  size_t depth;      // 1 for a tree of one leaf
  std::vector<BomTreeEntry> entries;
};

// Reads a file and checks its structure. Everything that is allocated is
// limited by the size of the file.
class BomStoreReader {
public:
  // The source must outlive the reader.
  explicit BomStoreReader(const Source &source);

  // Reads the header, the block table and the variables. Fails for ranges
  // outside of the file, ranges that overlap, blocks that are not aligned to
  // 'alignment', and variables with the same name or without a block.
  // With 'allowFreeBlocks', the block table may have what those of mkbom have:
  // a list of free blocks, which is not read, and unused blocks with all bits
  // set. A block within the count with all bits set is always taken as deleted.
  bool open(uint32_t alignment, std::string &error,
            bool allowFreeBlocks = false);

  // The blocks are numbered from 1 to this number.
  uint32_t getBlockCount() const;
  bool getBlockSize(uint32_t number, uint32_t &size, std::string &error) const;
  bool readBlock(uint32_t number, util::Bytes &data, std::string &error) const;

  const std::vector<std::pair<std::string, uint32_t>> &getVariables() const;
  // 0 if there is no such variable.
  uint32_t findVariable(const std::string &name) const;

  // Reads all nodes of a tree from the root and checks them: every node is
  // reached once, all leaves have the same depth and are linked in both
  // directions, the keys increase, a branch has the last key below each child
  // but the last, repeated keys match, and the count is right. A lookup from
  // the root then finds every key. Keys above 'maxKeyLength' bytes are an
  // error.
  bool readTree(uint32_t head, size_t maxKeyLength, BomTree &tree,
                std::string &error) const;

private:
  struct Walk;

  bool readVariables(uint32_t offset, uint32_t length, std::string &error);
  bool walk(uint32_t number, size_t depth, Walk &state, BomTree &tree,
            std::string &error) const;

  const Source &source;
  uint32_t used;                                     // blocks
  std::vector<std::pair<uint32_t, uint32_t>> blocks; // offset and length
  std::vector<std::pair<std::string, uint32_t>> variables;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_STORE_H
