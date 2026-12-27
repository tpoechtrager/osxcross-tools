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

#include "common/formats/image/hfs-btree-writer.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// A tree file, read with the layout of TN1150 by number.
struct Tree {
  Bytes data;
  uint32_t nodeSize;
  uint32_t depth, root, records, firstLeaf, lastLeaf, total, free;
  uint32_t maxKey, attributes;

  const uint8_t *node(uint32_t number) const {
    REQUIRE(number < total);
    return data.data() + size_t(number) * nodeSize;
  }

  Bytes record(uint32_t number, unsigned index) const {
    const uint8_t *n = node(number);
    const uint8_t *table = n + nodeSize - 2 * (index + 1);
    const size_t start = util::readBE16(table);
    const size_t end = util::readBE16(table - 2);
    REQUIRE(start >= 14 && start <= end && end <= nodeSize);
    return Bytes(n + start, n + end);
  }
};

Tree load(const image::HfsBTreeWriter &writer) {
  Tree tree;
  tree.data.resize(static_cast<size_t>(writer.size()));
  std::string error;
  // In pieces that do not fit the nodes.
  for (size_t at = 0; at < tree.data.size(); at += 1000)
    REQUIRE(writer.read(at, &tree.data[at],
                        std::min<size_t>(1000, tree.data.size() - at), error));

  const uint8_t *d = tree.data.data();
  CHECK_EQ(int(d[8]), 1); // the header node
  const uint8_t *h = d + 14;
  tree.depth = util::readBE16(h);
  tree.root = util::readBE32(h + 2);
  tree.records = util::readBE32(h + 6);
  tree.firstLeaf = util::readBE32(h + 10);
  tree.lastLeaf = util::readBE32(h + 14);
  tree.nodeSize = util::readBE16(h + 18);
  tree.maxKey = util::readBE16(h + 20);
  tree.total = util::readBE32(h + 22);
  tree.free = util::readBE32(h + 26);
  tree.attributes = util::readBE32(h + 38);
  CHECK_EQ(util::readBE32(h + 32), 65536u);
  CHECK_EQ(tree.data.size(), size_t(tree.total) * tree.nodeSize);
  CHECK_EQ(tree.data.size() % 65536, 0u);
  return tree;
}

// The map records of the header node and of the map nodes, put together.
Bytes readMap(const Tree &tree) {
  Bytes map = tree.record(0, 2);
  uint32_t next = util::readBE32(tree.data.data());

  while (next != 0) {
    CHECK_EQ(int(tree.node(next)[8]), 2);
    const Bytes more = tree.record(next, 0);
    CHECK_EQ(more.size(), size_t(tree.nodeSize) - 20);
    map.insert(map.end(), more.begin(), more.end());
    next = util::readBE32(tree.node(next));
  }

  return map;
}

bool isUsed(const Bytes &map, uint32_t node) {
  return map[node / 8] & (0x80 >> (node % 8));
}

Bytes makeKey(uint32_t number) {
  Bytes key(4);
  util::writeBE32(key.data(), number);
  return key;
}

// The data of record n has a length that depends on n.
Bytes makeData(uint32_t number) {
  return Bytes(8 + number % 40, static_cast<uint8_t>(number));
}

void checkTree(const image::HfsBTreeWriter &writer, uint32_t count) {
  const Tree tree = load(writer);
  CHECK_EQ(tree.records, count);
  CHECK_EQ(tree.depth == 0, count == 0);
  const Bytes map = readMap(tree);
  REQUIRE(map.size() * 8 >= tree.total);
  uint32_t used = 0;

  for (uint32_t i = 0; i < tree.total; ++i)
    used += isUsed(map, i);

  CHECK_EQ(used, tree.total - tree.free);

  for (uint32_t i = 0; i < tree.total; ++i)
    CHECK_EQ(isUsed(map, i), i < used);

  if (count == 0) {
    CHECK_EQ(tree.root, 0u);
    CHECK_EQ(tree.firstLeaf, 0u);
    return;
  }

  // The leaves, along their links, have all records in order.
  uint32_t number = tree.firstLeaf;
  uint32_t previous = 0;
  uint32_t seen = 0;

  while (number != 0) {
    const uint8_t *n = tree.node(number);
    CHECK_EQ(int(n[8]), 0xff);
    CHECK_EQ(int(n[9]), 1);
    CHECK_EQ(util::readBE32(n + 4), previous);

    for (unsigned i = 0; i < util::readBE16(n + 10); ++i, ++seen) {
      const Bytes record = tree.record(number, i);
      CHECK_EQ(util::readBE16(record.data()), 4u);
      CHECK_EQ(util::readBE32(record.data() + 2), seen);
      const Bytes expected = makeData(seen);
      CHECK(Bytes(record.begin() + 6, record.begin() + 6 + expected.size()) ==
            expected);
      CHECK_EQ(record.size() % 2, 0u);
    }

    previous = number;
    number = util::readBE32(n);
  }

  CHECK_EQ(seen, count);
  CHECK_EQ(previous, tree.lastLeaf);

  // Every key is found from the root: each index record has the first key of
  // the child.
  for (uint32_t key = 0; key < count; key += 1 + count / 97) {
    uint32_t at = tree.root;

    for (uint32_t level = tree.depth; level > 1; --level) {
      const uint8_t *n = tree.node(at);
      CHECK_EQ(int(n[8]), 0);
      CHECK_EQ(int(n[9]), int(level));
      uint32_t child = 0;

      for (unsigned i = 0; i < util::readBE16(n + 10); ++i) {
        const Bytes record = tree.record(at, i);

        if (util::readBE32(record.data() + 2) > key)
          break;

        child = util::readBE32(record.data() + record.size() - 4);
        const Bytes first = tree.record(child, 0);
        CHECK_EQ(util::readBE32(first.data() + 2),
                 util::readBE32(record.data() + 2));
      }

      REQUIRE(child != 0);
      at = child;
    }

    bool found = false;

    for (unsigned i = 0; i < util::readBE16(tree.node(at) + 10); ++i)
      found |= util::readBE32(tree.record(at, i).data() + 2) == key;

    CHECK(found);
  }
}

void build(image::HfsBTreeWriter &writer, uint32_t count) {
  std::string error;

  for (uint32_t i = 0; i < count; ++i)
    REQUIRE(writer.add(makeKey(i), makeData(i), error));

  REQUIRE(writer.finish(error));
}

} // unnamed namespace

TEST("an empty B-tree has a header node only") {
  image::HfsBTreeWriter writer(4096, 10, 2, 0);
  build(writer, 0);
  CHECK_EQ(writer.size(), 65536u);
  checkTree(writer, 0);
}

TEST("a B-tree with one leaf") {
  image::HfsBTreeWriter writer(4096, 516, 6, 0xcf);
  build(writer, 5);
  CHECK_EQ(load(writer).depth, 1u);
  checkTree(writer, 5);
}

TEST("a B-tree with index nodes of variable keys") {
  image::HfsBTreeWriter writer(512, 100, 6, 0);
  build(writer, 3000);
  CHECK(load(writer).depth >= 3);
  checkTree(writer, 3000);
}

TEST("a B-tree without variable keys pads the index keys") {
  image::HfsBTreeWriter writer(512, 20, 2, 0);
  build(writer, 500);
  const Tree tree = load(writer);
  REQUIRE(tree.depth >= 2);
  const Bytes record = tree.record(tree.root, 0);
  CHECK_EQ(util::readBE16(record.data()), 20u);
  CHECK_EQ(record.size(), 2 + 20 + 4u);
  checkTree(writer, 500);
}

// The header node of 512 bytes covers 2048 nodes, each map node 3936.
TEST("a B-tree with several map nodes") {
  image::HfsBTreeWriter writer(512, 100, 6, 0);
  build(writer, 150000);
  const Tree tree = load(writer);
  CHECK(tree.total > 2048 + 3936);
  checkTree(writer, 150000);
}

TEST("a B-tree refuses long keys and large records") {
  image::HfsBTreeWriter writer(512, 100, 6, 0);
  std::string error;
  CHECK(!writer.add(Bytes(101), Bytes(4), error));
  CHECK_EQ(error, "a B-tree key is too long");
  CHECK(!writer.add(Bytes(4), Bytes(500), error));
  CHECK_EQ(error, "a B-tree record does not fit into a node");
}

// Two index records of 260 byte keys do not fit into 512 bytes.
TEST("a B-tree refuses nodes that cannot hold two index records") {
  image::HfsBTreeWriter writer(512, 260, 6, 0);
  std::string error;

  for (int i = 0; i < 2; ++i) {
    Bytes key(260, 0);
    key[259] = static_cast<uint8_t>(i);
    REQUIRE(writer.add(key, Bytes(200), error));
  }

  CHECK(!writer.finish(error));
  CHECK_EQ(error, "the nodes of the B-tree are too small for two of its "
                  "longest keys");
}
