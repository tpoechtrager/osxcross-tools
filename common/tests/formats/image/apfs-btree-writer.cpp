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

// The nodes are read back by the reader of apfs/btree.h and node.h.

#include "common/formats/image/apfs/btree-writer.h"

#include "common/base/util/bytes.h"
#include "common/formats/image/apfs/btree.h"
#include "test-framework/test.h"

using namespace image::apfs;

namespace {

typedef std::vector<uint8_t> Bytes;

// The nodes of a tree as the block device of a container, at the blocks from 0.
class Image : public archive::Source {
public:
  explicit Image(const std::vector<Bytes> &nodes) {
    for (const Bytes &node : nodes)
      bytes.insert(bytes.end(), node.begin(), node.end());
  }

  uint64_t size() const override { return bytes.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    std::copy(bytes.begin() + offset, bytes.begin() + offset + count, buffer);
    return true;
  }

private:
  Bytes bytes;
};

std::vector<uint64_t> numbers(size_t count) {
  std::vector<uint64_t> ids(count);

  for (size_t i = 0; i < count; ++i)
    ids[i] = i;

  return ids;
}

// A key of an object map: the object and the transaction.
Bytes mapKey(uint64_t id) {
  Bytes key(16);
  util::writeLE64(key.data(), id);
  util::writeLE64(key.data() + 8, 1);
  return key;
}

Bytes mapValue(uint64_t block) {
  Bytes value(16);
  util::writeLE64(value.data() + 8, block);
  return value;
}

BTreeWriter makeMap(size_t count) {
  BTreeWriter tree(getObjectMapKind());
  std::string error;

  for (size_t i = 0; i < count; ++i)
    REQUIRE(tree.add(mapKey(i * 3 + 1), mapValue(i + 1000), error));

  tree.pack();
  return tree;
}

// Reads every record of a physical tree whose nodes are the blocks of the
// image in the order of the identifiers.
void checkMap(size_t count, size_t nodeCount, uint32_t levels) {
  const BTreeWriter tree = makeMap(count);
  CHECK_EQ(tree.nodeCount(), nodeCount);
  std::vector<Bytes> nodes;
  tree.build(numbers(tree.nodeCount()), nodes);
  const Image image(nodes);
  ObjectReader reader;
  reader.init(image, WriterBlockSize, nodes.size(), WriterTransaction);
  NodeCache cache(1 << 20);
  TreeSource source;
  source.root = 0;
  source.type = StoragePhysical | OBJECT_BTREE;
  source.subtype = OBJECT_MAP;
  Tree read;
  bool unsupported = false;
  std::string error;
  REQUIRE(read.open(reader, cache, source, unsupported, error));
  CHECK_EQ(read.recordCount(), count);
  CHECK_EQ(read.nodeCount(), nodeCount);
  CHECK_EQ(util::readLE16(nodes[0].data() + 34), levels - 1);
  Cursor cursor(read);
  REQUIRE(cursor.seek(Key(0, 0), error));

  for (size_t i = 0; i < count; ++i) {
    REQUIRE(cursor.valid());
    CHECK_EQ(cursor.key().high, i * 3 + 1);
    uint32_t size;
    CHECK_EQ(util::readLE64(cursor.valueData(size) + 8), i + 1000);
    REQUIRE(cursor.next(error));
  }

  CHECK(!cursor.valid());
}

} // unnamed namespace

TEST("an empty APFS tree is one leaf") {
  checkMap(0, 1, 1);

  BTreeWriter queue(getFreeQueueKind());
  queue.pack();
  std::vector<Bytes> nodes;
  queue.build({1027}, nodes);
  REQUIRE(nodes.size() == 1);
  const uint8_t *node = nodes[0].data();
  const ObjectHeader header = parseObjectHeader(node);
  CHECK_EQ(header.checksum, computeChecksum(node, WriterBlockSize));
  CHECK_EQ(header.id, 1027u);
  CHECK_EQ(header.type, 0x80000002u);
  CHECK_EQ(header.subtype, 9u);
  CHECK_EQ(util::readLE16(node + 32), 7u); // root, leaf, fixed sizes
  CHECK_EQ(util::readLE16(node + 42), 576u);
  const uint8_t *info = node + WriterBlockSize - TreeInfoSize;
  CHECK_EQ(util::readLE32(info), 0x0eu);
  CHECK_EQ(util::readLE32(info + 8), 16u);
  CHECK_EQ(util::readLE32(info + 12), 8u);
  CHECK_EQ(util::readLE32(info + 16), 16u);
  CHECK_EQ(util::readLE32(info + 20), 8u);
  CHECK_EQ(util::readLE64(info + 24), 0u);
  CHECK_EQ(util::readLE64(info + 32), 1u);
}

TEST("APFS trees with fixed sizes and two and three levels") {
  checkMap(1, 1, 1);
  // A root holds 111 records, another leaf 112.
  checkMap(111, 1, 1);
  checkMap(112, 3, 2);
  checkMap(113, 3, 2);
  checkMap(224, 3, 2);
  checkMap(225, 4, 2);
  // An index root holds 142 children, another index node 144.
  checkMap(142 * 112, 143, 2);
  checkMap(142 * 112 + 1, 146, 3);
  const BTreeWriter map = makeMap(1);
  std::vector<Bytes> nodes;
  map.build({7}, nodes);
  CHECK_EQ(util::readLE16(nodes[0].data() + 42), 448u);
}

TEST("APFS trees with variable sizes fill their nodes exactly") {
  // 8 records of 8 + 484 bytes are the 3936 bytes that a root holds behind a
  // table of 64 bytes.
  for (size_t extra = 0; extra <= 1; ++extra) {
    BTreeWriter tree(getExtentReferenceTreeKind());
    std::string error;

    for (uint64_t i = 0; i < 8; ++i) {
      Bytes key(8);
      util::writeLE64(key.data(), i + 1);
      REQUIRE(tree.add(key, Bytes(484 + (i == 7 ? extra : 0)), error));
    }

    tree.pack();
    CHECK_EQ(tree.nodeCount(), extra == 0 ? 1u : 3u);
    std::vector<Bytes> nodes;
    tree.build(numbers(tree.nodeCount()), nodes);

    for (size_t i = 0; i < nodes.size(); ++i) {
      Node node;
      NodeLayout layout;
      layout.format = KEY_RECORD;
      std::string reason;
      REQUIRE(node.parse(Bytes(nodes[i]), layout, i == 0, reason));
    }
  }
}

TEST("APFS index keys are the first keys of the children") {
  BTreeWriter tree(getFsTreeKind());
  std::string error;

  for (uint64_t i = 0; i < 3000; ++i) {
    // Keys of inodes: the identifier and the type 3.
    Bytes key(8);
    util::writeLE64(key.data(), (i + 1) | uint64_t(3) << 60);
    REQUIRE(tree.add(key, Bytes(1000 + i % 7), error));
  }

  tree.pack();
  std::vector<uint64_t> ids(tree.nodeCount());

  for (size_t i = 0; i < ids.size(); ++i)
    ids[i] = 5000 + i;

  std::vector<Bytes> nodes;
  tree.build(ids, nodes);
  NodeLayout layout;
  layout.format = KEY_RECORD;
  Node root;
  REQUIRE(root.parse(Bytes(nodes[0]), layout, true, error));
  CHECK_EQ(root.level(), 2u);
  uint64_t next = 0;

  for (uint32_t i = 0; i < root.count(); ++i) {
    uint32_t size;
    const uint64_t child = util::readLE64(root.valueData(i, size));
    Node index;
    REQUIRE(index.parse(Bytes(nodes[child - 5000]), layout, false, error));
    CHECK(index.key(0) == root.key(i));

    for (uint32_t j = 0; j < index.count(); ++j) {
      const uint64_t leafId = util::readLE64(index.valueData(j, size));
      Node leaf;
      REQUIRE(leaf.parse(Bytes(nodes[leafId - 5000]), layout, false, error));
      CHECK_EQ(parseObjectHeader(nodes[leafId - 5000].data()).id, leafId);
      CHECK(leaf.key(0) == index.key(j));

      for (uint32_t k = 0; k < leaf.count(); ++k)
        CHECK_EQ(leaf.key(k).high >> 4, ++next);
    }
  }

  CHECK_EQ(next, 3000u);
  const uint8_t *info = nodes[0].data() + WriterBlockSize - TreeInfoSize;
  CHECK_EQ(util::readLE32(info), 0x42u);
  CHECK_EQ(util::readLE32(info + 16), 8u);
  CHECK_EQ(util::readLE32(info + 20), 1006u);
  CHECK_EQ(util::readLE64(info + 24), 3000u);
  CHECK_EQ(util::readLE64(info + 32), tree.nodeCount());
}

TEST("APFS records that do not fit into a node are refused") {
  BTreeWriter tree(getFsTreeKind());
  std::string error;
  CHECK(tree.add(Bytes(138), Bytes(3804), error));
  CHECK(tree.add(Bytes(8), Bytes(3968), error));
  CHECK(!tree.add(Bytes(8), Bytes(3969), error));
  CHECK_EQ(error, "a record is too large for a B-tree node");
  CHECK(!tree.add(Bytes(1981), Bytes(1), error));
  BTreeWriter map(getObjectMapKind());
  CHECK(!map.add(Bytes(16), Bytes(8), error));
}

// A root of 4000 bytes and a table of 64 hold at most 3936 bytes of one
// record, and two index records with keys of 1960 bytes.
TEST("an APFS tree with fixed sizes too large for its nodes") {
  static const struct {
    uint32_t keySize;
    uint32_t valueSize;
    bool fits;
  } Cases[] = {{16, 3920, true},  {16, 3921, false},
               {1960, 8, true},   {1961, 8, false},
               {16, 4100, false}, {2048, 16, false},
               {0x80000000u, 0x80000000u, false}};

  for (const auto &test : Cases) {
    ut::Context context(std::to_string(test.keySize) + " and " +
                        std::to_string(test.valueSize) + " bytes");
    BTreeWriter tree(BTreeKind(StoragePhysical, image::apfs::OBJECT_MAP, 0,
                               test.keySize, test.valueSize));
    std::string error;
    // The huge sizes would not fit into memory.
    const size_t keySize = std::min<size_t>(test.keySize, 8192);
    const size_t valueSize = std::min<size_t>(test.valueSize, 8192);
    CHECK_EQ(tree.add(Bytes(keySize), Bytes(valueSize), error), test.fits);

    if (!test.fits)
      continue;

    REQUIRE(tree.add(Bytes(keySize, 1), Bytes(valueSize), error));
    REQUIRE(tree.add(Bytes(keySize, 2), Bytes(valueSize), error));
    tree.pack();
    std::vector<uint64_t> ids;

    for (size_t i = 0; i < tree.nodeCount(); ++i)
      ids.push_back(i + 1);

    std::vector<Bytes> nodes;
    tree.build(ids, nodes);
    CHECK_EQ(nodes.size(), tree.nodeCount());
  }
}
