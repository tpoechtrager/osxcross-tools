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
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/tests/harness/car-check.h"
#include "test-framework/test.h"

namespace {

using archive::BomTreePair;

// The layouts of asset catalogs.
const archive::BomStoreLayout CarLayout = {16, 256, 8};
const archive::BomTreeLayout CarTree = {4096, archive::BOM_KEYS_REPEATED, 256};
const archive::BomTreeLayout CarInlineTree = {1024, archive::BOM_KEYS_INLINE,
                                              64};
// A node of this size holds six entries.
const uint32_t SmallPage = 64;

util::Bytes number(uint32_t value) {
  util::Bytes bytes;
  util::appendBE32(bytes, value);
  return bytes;
}

// Keys of four bytes, or of different lengths.
util::Bytes makeKey(uint32_t i, bool sameLength) {
  util::Bytes key = number(i * 3);
  if (!sameLength)
    key.resize(4 + i % 5, 'x');
  return key;
}

std::vector<BomTreePair> addPairs(archive::BomStoreWriter &store, size_t count,
                                  archive::BomTreeKeys keys, bool sameLength) {
  std::vector<BomTreePair> pairs;
  for (size_t i = 0; i < count; ++i) {
    const uint32_t index = static_cast<uint32_t>(i);
    BomTreePair pair;
    pair.value = store.add(number(index + 1000));
    pair.key = keys == archive::BOM_KEYS_INLINE
                   ? index * 3
                   : store.add(makeKey(index, sameLength));
    pairs.push_back(pair);
  }
  return pairs;
}

util::Bytes writeStore(const archive::BomStoreWriter &store) {
  compress::MemorySink sink;
  std::string error;
  if (!store.write(sink, error))
    FAIL("cannot write the store: " + error);
  return sink.bytes;
}

// A file with one tree, which has the name "TREE".
util::Bytes makeTreeFile(const archive::BomTreeLayout &layout, size_t count,
                         bool sameLength = true) {
  archive::BomStoreWriter store(CarLayout);
  const std::vector<BomTreePair> pairs =
      addPairs(store, count, layout.keys, sameLength);
  uint32_t head;
  std::string error;
  if (!store.addTree(layout, pairs, head, error) ||
      !store.addVariable("TREE", head, error))
    FAIL("cannot make the tree: " + error);
  return writeStore(store);
}

// The error of reading the file and its tree, or an empty string.
std::string readTreeFile(const util::Bytes &file, archive::BomTree &tree) {
  const archive::MemorySource source(file);
  archive::BomStoreReader reader(source);
  std::string error;
  if (!reader.open(CarLayout.alignment, error) ||
      !reader.readTree(reader.findVariable("TREE"), 64, tree, error))
    return error.empty() ? "no reason" : error;
  return "";
}

void checkTree(const archive::BomTreeLayout &layout, size_t count,
               bool sameLength, size_t depth) {
  const std::string name = std::to_string(count) + " entries: ";
  archive::BomTree tree;
  CHECK_EQ(name + readTreeFile(makeTreeFile(layout, count, sameLength), tree),
           name);
  CHECK_EQ(tree.depth, depth);
  REQUIRE(tree.entries.size() == count);
  for (size_t i = 0; i < count; ++i) {
    const uint32_t index = static_cast<uint32_t>(i);
    if (layout.keys == archive::BOM_KEYS_INLINE)
      REQUIRE(tree.entries[i].number == index * 3);
    else
      REQUIRE(tree.entries[i].key == makeKey(index, sameLength));
  }
}

} // unnamed namespace

TEST("a BOMStore tree holds all entries at the limits of its pages") {
  for (size_t count : {0, 1, 255, 256, 257, 509, 510})
    checkTree(CarTree, count, true, 1);
  for (size_t count : {511, 512, 513, 2000})
    checkTree(CarTree, count, true, 2);
  // The gap before the repeated keys takes the room of an entry for some sizes.
  for (uint32_t size : {64, 67, 68, 69, 71, 72, 76, 79}) {
    const archive::BomTreeLayout layout = {size, archive::BOM_KEYS_REPEATED, 0};
    const size_t entries = size < 72 ? 6 : 7;
    checkTree(layout, entries, true, 1);
    checkTree(layout, entries + 1, true, 2);
    checkTree(layout, 100, true, 3);
    CHECK_EQ(harness::checkCarBom(makeTreeFile(layout, 100)).error, "");
  }
  for (size_t count : {0, 1, 63, 64, 65, 125, 126})
    checkTree(CarInlineTree, count, true, 1);
  for (size_t count : {127, 128, 129, 1000})
    checkTree(CarInlineTree, count, true, 2);
}

TEST("a BOMStore tree has as many levels as it needs") {
  // One branch gets up to 126 leaves of 64 entries.
  checkTree(CarInlineTree, 126 * 64, true, 2);
  checkTree(CarInlineTree, 127 * 64, true, 3);

  for (archive::BomTreeKeys keys :
       {archive::BOM_KEYS_IN_BLOCKS, archive::BOM_KEYS_REPEATED,
        archive::BOM_KEYS_INLINE})
    for (bool sameLength : {true, false}) {
      const archive::BomTreeLayout layout = {SmallPage, keys, 0};
      checkTree(layout, 6, sameLength, 1);
      checkTree(layout, 7, sameLength, 2);
      checkTree(layout, 36, sameLength, 2);
      checkTree(layout, 37, sameLength, 3);
      checkTree(layout, 217, sameLength, 4);
    }
}

TEST("a BOMStore tree of an asset catalog has the layout of actool") {
  const util::Bytes file = makeTreeFile(CarTree, 511);
  const archive::MemorySource source(file);
  archive::BomStoreReader reader(source);
  std::string error;
  REQUIRE(reader.open(16, error));

  // 511 keys and values, two leaves, one branch and the head.
  CHECK_EQ(reader.getBlockCount(), 1026u);
  // The table has a multiple of eight entries.
  CHECK_EQ(util::readBE32(&file[util::readBE32(&file[16])]), 1032u);
  CHECK_EQ(reader.findVariable("TREE"), 1026u);
  CHECK_EQ(reader.findVariable("tree"), 0u);

  util::Bytes head, leaf, last, branch;
  REQUIRE(reader.readBlock(1026, head, error) &&
          reader.readBlock(1023, leaf, error) &&
          reader.readBlock(1024, last, error) &&
          reader.readBlock(1025, branch, error));
  CHECK_EQ(util::toHex(head), "74726565000000010000040100001000000001ff"
                              "000000000400000000");
  // Each node is a page and the repeated keys.
  CHECK_EQ(leaf.size(), 4096u + 256 * 4);
  CHECK_EQ(last.size(), 4096u + 255 * 4);
  CHECK_EQ(branch.size(), 4096u + 4);
  CHECK_EQ(util::toHex(util::Bytes(leaf.begin(), leaf.begin() + 20)),
           "0001010000000400000000000000000100000002");
  // The branch: the first leaf, the block of its last key, the second leaf
  // and the bytes of the key.
  CHECK_EQ(util::toHex(util::Bytes(branch.begin(), branch.begin() + 32)),
           "000000010000000000000000000003ff00000200"
           "00000400000002fd00000000");

  // A small file has a table of 256 entries.
  const util::Bytes small = makeTreeFile(CarInlineTree, 1);
  CHECK_EQ(util::readBE32(&small[util::readBE32(&small[16])]), 256u);
}

TEST("a BOMStore block can come from a source") {
  const util::Bytes data(3000001, 0x5a);
  util::Bytes files[2];
  for (int i = 0; i < 2; ++i) {
    archive::BomStoreWriter store(CarLayout);
    std::string error;
    store.add(number(1));
    const uint32_t block =
        i ? store.add(std::make_shared<archive::BufferSource>(data))
          : store.add(data);
    store.add(number(2));
    REQUIRE(store.addVariable("DATA", block, error));
    files[i] = writeStore(store);
  }
  CHECK(files[0] == files[1]);
  const archive::MemorySource source(files[1]);
  archive::BomStoreReader reader(source);
  std::string error;
  util::Bytes read;
  REQUIRE(reader.open(16, error));
  CHECK(reader.readBlock(2, read, error));
  CHECK(read == data);
}

TEST("the BOMStore reader reads the Bom of an installer package") {
  std::vector<archive::BomEntry> entries(1500);
  for (size_t i = 0; i < entries.size(); ++i) {
    entries[i].parent = i ? 0 : archive::NoBomEntry;
    entries[i].name = i ? "file" + std::to_string(i) : ".";
    entries[i].type = i ? archive::BOM_FILE : archive::BOM_DIRECTORY;
  }
  util::Bytes bom;
  std::string error;
  REQUIRE(archive::writeBom(entries, {}, bom, error));
  const archive::MemorySource source(bom);
  archive::BomStoreReader reader(source);
  REQUIRE(reader.open(1, error));
  CHECK_EQ(reader.getVariables().size(), 5u);
  for (const char *name : {"Paths", "HLIndex", "Size64"}) {
    archive::BomTree tree;
    std::string treeError;
    CHECK(reader.readTree(reader.findVariable(name), 4096, tree, treeError));
    CHECK_EQ(treeError, "");
    CHECK_EQ(tree.keyLength, -1);
    CHECK_EQ(tree.entries.size(), std::string(name) == "Paths" ? 1500u : 0u);
  }
}

TEST("the BOMStore writer refuses trees and variables that are not valid") {
  archive::BomStoreWriter store(CarLayout);
  const uint32_t a = store.add(util::toBytes("a"));
  const uint32_t b = store.add(util::toBytes("b"));
  const uint32_t empty = store.reserve();
  uint32_t head;
  const auto tree = [&](const archive::BomTreeLayout &layout,
                        const std::vector<BomTreePair> &pairs) {
    std::string error;
    return store.addTree(layout, pairs, head, error) ? "" : error;
  };
  CHECK_EQ(tree(CarTree, {{a, a}, {a, b}}), "");
  CHECK_EQ(tree(CarTree, {{a, b}, {a, a}}),
           "the keys of a tree are not sorted");
  CHECK_EQ(tree(CarTree, {{a, a}, {a, a}}),
           "the keys of a tree are not sorted");
  CHECK_EQ(tree(CarInlineTree, {{a, 7}, {a, 7}}),
           "the keys of a tree are not sorted");
  for (uint32_t key : {0u, empty, 1000u})
    CHECK_EQ(tree(CarTree, {{a, key}}), "a key of a tree has no block");
  for (uint32_t pageSize : {0u, 63u, 65537u})
    CHECK_EQ(tree({pageSize, archive::BOM_KEYS_REPEATED, 0}, {}),
             "invalid page size of a tree");

  std::string error;
  CHECK(store.addVariable("A", a, error));
  CHECK(!store.addVariable("A", b, error));
  CHECK_EQ(error, "invalid variable of a BOMStore file: A");
  CHECK(!store.addVariable("", a, error));
  CHECK(!store.addVariable(std::string(256, 'x'), a, error));
  CHECK(!store.addVariable("B", 0, error));
  CHECK(!store.addVariable("B", 1000, error));
}

TEST("a BOMStore file of 4 GiB is refused before anything is written") {
  class Large : public archive::Source {
  public:
    explicit Large(uint64_t length) : length(length) {}
    uint64_t size() const override { return length; }
    bool read(uint64_t, uint8_t *, size_t, std::string &) const override {
      FAIL("the source is read");
    }

  private:
    uint64_t length;
  };
  const uint64_t max = std::numeric_limits<uint64_t>::max();
  for (const auto &sizes : std::vector<std::vector<uint64_t>>{
           {UINT32_MAX - 1000},
           {max},
           {max, 1000},
           {max - 511},
           {uint64_t(1) << 63, uint64_t(1) << 63}}) {
    archive::BomStoreWriter store(CarLayout);
    for (uint64_t size : sizes)
      store.add(std::make_shared<Large>(size));
    store.add(number(1));
    compress::MemorySink sink;
    std::string error;
    CHECK(!store.write(sink, error));
    CHECK_EQ(error, "the Bom would be larger than 4 GiB");
    CHECK(sink.bytes.empty());
  }
}

namespace {

// Changes one 32-bit number of a file.
struct Damage {
  std::string error;
  std::function<size_t(const util::Bytes &file)> position;
  uint32_t value;
};

size_t tableEntry(const util::Bytes &file, uint32_t block) {
  return util::readBE32(&file[16]) + 4 + 8 * block;
}

size_t blockOffset(const util::Bytes &file, uint32_t block) {
  return util::readBE32(&file[tableEntry(file, block)]);
}

} // unnamed namespace

TEST("the BOMStore reader refuses files that are not consistent") {
  // Blocks 1 to 1022 are values and keys in turn, then come the leaves 1023 and
  // 1024, the branch 1025 and the head 1026.
  const util::Bytes file = makeTreeFile(CarTree, 511);
  const auto at = [](size_t position) {
    return [=](const util::Bytes &) { return position; };
  };
  const auto entryOf = [](uint32_t block, size_t field) {
    return [=](const util::Bytes &bytes) {
      return tableEntry(bytes, block) + 4 * field;
    };
  };
  const auto inBlock = [](uint32_t block, size_t position) {
    return [=](const util::Bytes &bytes) {
      return blockOffset(bytes, block) + position;
    };
  };
  const std::string outside =
      "the block table or the variables are outside of the file";
  const std::string block3 = "block 3 is outside of the file or not aligned";
  const uint32_t first = static_cast<uint32_t>(blockOffset(file, 1));

  const Damage damages[] = {
      {"not a BOMStore file", at(0), 0},
      {"unknown version of a BOMStore file", at(8), 2},
      {"wrong size of the block table", at(12), 1032},
      {"an unused entry of the block table is not empty", at(12), 1025},
      {outside, at(16), 0x7ffffff0},
      {outside, at(16), 16},
      {outside, at(20), 0},
      {outside, at(20), 0x7fffffff},
      {outside, at(24), 0xfffffff0},
      {"the variables are cut off", at(28), 10},
      {"wrong size of the variables", at(28), 14},
      {block3, entryOf(3, 0), first + 1},
      {block3, entryOf(3, 0), 0xfffffff0},
      {block3, entryOf(3, 1), 0x7fffffff},
      {"blocks overlap", entryOf(3, 0), first},
      {"an unused entry of the block table is not empty", entryOf(0, 1), 1},
      {"an unused entry of the block table is not empty", entryOf(1031, 1), 1},
      {"the file has a list of free blocks", entryOf(1032, 0), 1},
      {"wrong head of a tree", inBlock(1026, 0), 0},
      {"wrong head of a tree", inBlock(1026, 4), 2},
      {"there is no block 1100", inBlock(1026, 8), 1100},
      {"wrong size of a node of a tree", inBlock(1026, 8), 1},
      {"wrong layout of a tree", inBlock(1026, 12), 63},
      {"wrong size of a node of a tree", inBlock(1026, 12), 2048},
      {"wrong number of entries in a tree", inBlock(1026, 16), 510},
      {"wrong number of entries in a tree", inBlock(1026, 16), 512},
      {"wrong layout of a tree", inBlock(1026, 21), 0},
      {"wrong layout of a tree", inBlock(1026, 21), 65},
      {"wrong layout of a tree", inBlock(1026, 25), 1},
      {"wrong number of keys in a node of a tree", inBlock(1025, 0), 0x20001},
      {"wrong number of keys in a node of a tree", inBlock(1025, 0), 0},
      {"wrong number of keys in a node of a tree", inBlock(1023, 0), 0x101ff},
      {"wrong size of a node of a tree", inBlock(1023, 0), 0x100ff},
      {"a branch of a tree has a link", inBlock(1025, 4), 1023},
      {"the leaves of a tree are not linked in their order", inBlock(1025, 12),
       1024},
      {"a node of a tree is used twice", inBlock(1025, 20), 1023},
      {"a node of a tree is used twice", inBlock(1025, 20), 1025},
      {"a branch of a tree does not have the last key of its child",
       inBlock(1025, 16), 510},
      {"a repeated key of a tree is wrong", inBlock(1025, 24), 1},
      {"a node of a tree has data after its keys", inBlock(1025, 28), 1},
      {"the leaves of a tree are not linked in their order", inBlock(1023, 4),
       0},
      {"the leaves of a tree are not linked in their order", inBlock(1023, 8),
       1024},
      {"the leaves of a tree are not linked in their order", inBlock(1024, 8),
       0},
      {"the last leaf of a tree has a next one", inBlock(1024, 4), 1023},
      {"an entry of a tree has no block", inBlock(1023, 12), 0},
      {"an entry of a tree has no block", inBlock(1023, 12), 1027},
      {"there is no block 0", inBlock(1023, 16), 0},
      {"wrong size of a key of a tree", inBlock(1023, 16), 1023},
      {"the keys of a tree are not sorted", inBlock(1023, 24), 2},
      {"a repeated key of a tree is wrong", inBlock(1023, 12 + 256 * 8 + 4), 1},
      {"wrong number of keys in a node of a tree", inBlock(1023, 12 + 256 * 8),
       1}};

  archive::BomTree tree;
  CHECK_EQ(readTreeFile(file, tree), "");
  for (const Damage &damage : damages) {
    util::Bytes changed = file;
    const size_t position = damage.position(file);
    util::writeBE32(&changed[position], damage.value);
    const std::string where = " (" + std::to_string(position) + ", " +
                              std::to_string(damage.value) + ")";
    CHECK_EQ(readTreeFile(changed, tree) + where, damage.error + where);
  }

  util::Bytes inlined = makeTreeFile(CarInlineTree, 3);
  util::writeBE32(&inlined[blockOffset(inlined, 4) + 16], 3);
  CHECK_EQ(readTreeFile(inlined, tree), "the keys of a tree are not sorted");

  for (size_t size : {size_t(0), size_t(511), size_t(512), file.size() - 1})
    CHECK(!readTreeFile(util::Bytes(file.begin(), file.begin() + size), tree)
               .empty());
}

TEST("the BOMStore reader skips the entry of a deleted block") {
  archive::BomStoreWriter store(CarLayout);
  const std::vector<BomTreePair> pairs =
      addPairs(store, 3, CarTree.keys, true);
  const uint32_t deleted = store.add(number(1));
  uint32_t head;
  std::string error;
  REQUIRE(store.addTree(CarTree, pairs, head, error));
  REQUIRE(store.addVariable("TREE", head, error));
  util::Bytes file = writeStore(store);
  util::writeBE32(&file[tableEntry(file, deleted)], UINT32_MAX);
  util::writeBE32(&file[tableEntry(file, deleted) + 4], UINT32_MAX);

  archive::BomTree tree;
  CHECK_EQ(readTreeFile(file, tree), "");
  // Only the whole entry means that the block was deleted.
  util::writeBE32(&file[tableEntry(file, deleted) + 4], 4);
  CHECK(!readTreeFile(file, tree).empty());
}

TEST("a script finds every key of a BOMStore tree through its branches") {
  const struct {
    archive::BomTreeLayout layout;
    size_t count;
    bool sameLength;
  } cases[] = {{CarTree, 0, true},
               {CarTree, 510, true},
               {CarTree, 511, true},
               {CarTree, 1500, false},
               {CarInlineTree, 126, true},
               {CarInlineTree, 127, true},
               {CarInlineTree, 127 * 64, true},
               {{SmallPage, archive::BOM_KEYS_REPEATED, 0}, 217, true},
               {{SmallPage, archive::BOM_KEYS_REPEATED, 0}, 217, false},
               {{SmallPage, archive::BOM_KEYS_INLINE, 0}, 217, true}};
  for (const auto &test : cases) {
    const std::string name = std::to_string(test.count) + " entries: ";
    const util::Bytes file =
        makeTreeFile(test.layout, test.count, test.sameLength);
    CHECK_EQ(name + harness::checkCarBom(file).error, name);
  }
}

TEST("the script finds one wrong number in the container") {
  // The blocks are those of the test above for the reader.
  const util::Bytes file = makeTreeFile(CarTree, 511);
  const util::Bytes inlined = makeTreeFile(CarInlineTree, 127);
  const size_t leaf = blockOffset(file, 1023);
  const size_t branch = blockOffset(file, 1025);
  // The blocks 1 to 127 are values, then come two leaves and the branch.
  const size_t inlineLeaf = blockOffset(inlined, 128);
  const size_t inlineBranch = blockOffset(inlined, 130);
  const struct {
    const char *error;
    const util::Bytes &file;
    size_t position;
    uint32_t value;
  } damages[] = {
      {"list of free blocks", file, tableEntry(file, 1032), 1},
      {"TREE: repeated key 0 of the node 1025", file, branch + 24, 0},
      // The key of another entry, with the links of the leaves unchanged.
      {"TREE: repeated key 0 of the node 1025", file, branch + 16, 510},
      {"TREE: separator after the leaf 128", inlined, inlineBranch + 16, 190},
      // The number of a block instead of the key.
      {"TREE: order of the keys in the node 128", inlined, inlineLeaf + 16,
       130},
      {"TREE node: block 1023 is the TREE node", file, branch + 20, 1023},
      {"TREE node: block 1 is the TREE value", file, branch + 20, 1},
      {"TREE: repeated key 0 of the node 1023", file, leaf + 16, 4},
      {"TREE: links of the leaf 1023", file, leaf + 4, 0}};
  for (const auto &damage : damages) {
    util::Bytes changed = damage.file;
    util::writeBE32(&changed[damage.position], damage.value);
    CHECK_EQ(harness::checkCarBom(changed).error, std::string(damage.error));
  }

  // Two entries of a leaf with their copies of the keys.
  util::Bytes swapped = file;
  std::swap_ranges(&swapped[leaf + 12], &swapped[leaf + 20],
                   &swapped[leaf + 20]);
  std::swap_ranges(&swapped[leaf + 12 + 256 * 8 + 4],
                   &swapped[leaf + 12 + 256 * 8 + 8],
                   &swapped[leaf + 12 + 256 * 8 + 8]);
  CHECK_EQ(harness::checkCarBom(swapped).error,
           "TREE: order of the keys in the node 1023");
  archive::BomTree tree;
  CHECK_EQ(readTreeFile(swapped, tree), "the keys of a tree are not sorted");
}

TEST("the script reads a block for many keys only if it can be one") {
  const auto check = [](size_t keySize, uint32_t pageSize) {
    archive::BomStoreWriter store(CarLayout);
    const uint32_t key = store.add(util::Bytes(keySize, 'k'));
    util::Bytes node;
    util::appendBE16(node, 1);
    util::appendBE16(node, 510);
    node.resize(12);
    for (uint32_t i = 0; i < 510; ++i) {
      util::append(node, number(store.add(number(i))));
      util::append(node, number(key));
    }
    node.resize(pageSize);
    util::Bytes head = util::toBytes("tree");
    for (uint32_t value : {1u, store.add(node), pageSize, 510u})
      util::append(head, number(value));
    head.push_back(0);
    util::append(head, number(UINT32_MAX));
    util::append(head, number(0));
    std::string error;
    REQUIRE(store.addVariable("TREE", store.add(head), error));
    return harness::checkCarBom(writeStore(store)).error;
  };
  CHECK_EQ(check(4096, 4096), "TREE: order of the keys in the node 512");
  CHECK_EQ(check(4097, 4096), "TREE: length of a key");
  CHECK_EQ(check(4096, 65537), "TREE: page size");
}
