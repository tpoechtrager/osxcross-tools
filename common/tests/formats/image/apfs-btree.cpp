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

// The objects, nodes, trees and cursors of an APFS container.

#include <random>

#include "common/formats/image/apfs/file-system.h"
#include "common/tests/harness/apfs-image.h"
#include "test-framework/test.h"

namespace {

using namespace image::apfs;
namespace built = harness::apfs;

typedef built::Record Record;

// Inodes with the identifiers 10, 20, 30, ...
std::vector<Record> makeInodes(size_t count) {
  std::vector<Record> records;

  for (size_t i = 1; i <= count; i++)
    records.push_back(built::makeRecord(10 * i, RECORD_INODE));

  return records;
}

// The key of a directory entry with a hash in front of its name.
Record makeEntry(uint64_t directory, uint32_t hash, const std::string &name) {
  util::Bytes rest;
  built::appendLE(rest, hash << 10 | (name.size() + 1), 4);
  util::append(rest, name);
  rest.push_back(0);
  return built::makeRecord(directory, RECORD_DIR_ENTRY, rest);
}

// The volume of an image that is opened when it is needed.
struct Opened {
  explicit Opened(const built::Image &image, size_t cache = 1u << 20)
      : source(image.data), container(cache), result(DAMAGED) {
    result = container.open(source, error);

    if (result == OPENED)
      result = files.open(container, container.volumes()[0], error);
  }

  archive::MemorySource source;
  Container container;
  FileSystem files;
  std::string error;
  Result result;
};

// Reads all records; true if there was no error.
bool readAll(const Tree &tree, std::vector<util::Bytes> &keys,
             std::string &error) {
  Cursor cursor(tree);
  bool ok = cursor.seek(Key(), error);

  while (ok && cursor.valid()) {
    uint32_t size;
    const uint8_t *key = cursor.keyData(size);
    keys.push_back(util::Bytes(key, key + size));
    ok = cursor.next(error);
  }

  return ok;
}

// The message of the first failure when the image is opened and all records
// are read.
std::string failure(const built::Image &image) {
  Opened opened(image);
  std::vector<util::Bytes> keys;

  if (opened.result == OPENED)
    readAll(opened.files.records(), keys, opened.error);

  return opened.error;
}

} // unnamed namespace

TEST("APFS checksum") {
  util::Bytes block(4096);

  for (size_t i = 8; i < block.size(); i++)
    block[i] = static_cast<uint8_t>((i - 8) * 7 + 3);

  // From a program in Python that follows the reference.
  CHECK_EQ(computeChecksum(block.data(), block.size()), 0x1c193445c3b48774ull);

  // The largest sums, which must not overflow.
  block.assign(65536, 0xff);
  CHECK_EQ(computeChecksum(block.data(), block.size()), 0xffffffffffffffffull);
}

TEST("APFS keys are ordered by identifier, type and number") {
  CHECK(makeRecordKey(2, RECORD_INODE) < makeRecordKey(2, RECORD_DIR_ENTRY));
  CHECK(makeRecordKey(2, RECORD_FILE_INFO) < makeRecordKey(3, RECORD_INODE));
  CHECK(makeRecordKey(2, RECORD_FILE_EXTENT, 4096) <
        makeRecordKey(2, RECORD_FILE_EXTENT, 8192));
  CHECK(!(makeRecordKey(2, RECORD_INODE) < makeRecordKey(2, RECORD_INODE)));
  CHECK(makeRecordKey(RecordIdMask, RECORD_INODE).major ==
        0xfffffffffffffff3ull);
}

// Every seek is compared with a search in the sorted list of the records.
TEST("APFS cursor finds every record in trees of one to four levels") {
  for (size_t count : {0, 1, 4, 5, 13, 30, 60}) {
    for (bool sealed : {false, true}) {
      ut::Context context(std::to_string(count) + (sealed ? " sealed" : ""));
      built::Image::Options options;
      options.sealed = sealed;
      options.leafRecords = count == 60 ? 3 : 4;
      options.fanout = count == 60 ? 3 : 2;
      options.records = makeInodes(count);
      const built::Image image(options);
      // One cache that holds all nodes and one that holds hardly any.
      Opened large(image);
      Opened small(image, 1);
      REQUIRE(large.result == OPENED);
      REQUIRE(small.result == OPENED);
      CHECK_EQ(large.files.records().recordCount(), count);

      std::vector<util::Bytes> keys;
      std::string error;
      REQUIRE(readAll(small.files.records(), keys, error));
      REQUIRE(keys.size() == count);

      for (size_t i = 0; i < count; i++)
        CHECK(keys[i] == options.records[i].key);

      Cursor largeCursor(large.files.records());
      Cursor smallCursor(small.files.records());
      std::mt19937 random(1);

      for (size_t round = 0; round < 1500; round++) {
        const uint64_t id = round < 700 ? round : random() % 700;
        Cursor &cursor = (round & 1) != 0 ? largeCursor : smallCursor;
        const Key key = makeRecordKey(id, RECORD_INODE);

        // The first record with 10 * n >= id.
        const uint64_t first = id < 10 ? 1 : (id + 9) / 10;
        REQUIRE(cursor.seek(key, error));
        CHECK_EQ(cursor.valid(), first <= count);

        if (cursor.valid()) {
          CHECK_EQ(cursor.key().major >> 4, first * 10);
          REQUIRE(cursor.next(error));
          CHECK_EQ(cursor.valid(), first < count);

          if (cursor.valid())
            CHECK_EQ(cursor.key().major >> 4, first * 10 + 10);
        }

        // The last record with 10 * n <= id.
        const uint64_t last = std::min<uint64_t>(id / 10, count);
        REQUIRE(cursor.seekLast(key, error));
        CHECK_EQ(cursor.valid(), last != 0);

        if (cursor.valid())
          CHECK_EQ(cursor.key().major >> 4, last * 10);
      }
    }
  }
}

TEST("APFS cursor goes to the previous leaf if a key is between two") {
  built::Image::Options options;
  options.records = makeInodes(8);
  options.records[4] = built::makeRecord(55, RECORD_INODE);
  built::Image image(options);
  // The index says 45, the leaf starts with 55.
  image.block(built::RootNode)[image.keyOffset(built::RootNode, 1)] = 45;
  image.finish();
  Opened opened(image);
  REQUIRE(opened.result == OPENED);
  Cursor cursor(opened.files.records());
  std::string error;
  REQUIRE(cursor.seekLast(makeRecordKey(50, RECORD_INODE), error));
  REQUIRE(cursor.valid());
  CHECK_EQ(cursor.key().major >> 4, 40u);
  REQUIRE(cursor.seek(makeRecordKey(50, RECORD_INODE), error));
  REQUIRE(cursor.valid());
  CHECK_EQ(cursor.key().major >> 4, 55u);
}

// Names with the same hash fill several leaves; the index has their key more
// than once.
TEST("APFS cursor finds the first of equal keys") {
  built::Image::Options options;
  options.leafRecords = 2;
  options.records = makeInodes(3);
  options.records.push_back(built::makeRecord(35, RECORD_INODE));

  for (char name = 'a'; name < 'k'; name++)
    options.records.push_back(makeEntry(35, 77, std::string(1, name)));

  options.records.push_back(built::makeRecord(40, RECORD_INODE));
  const built::Image image(options);
  Opened opened(image);
  REQUIRE(opened.result == OPENED);
  Cursor cursor(opened.files.records());
  std::string error;

  for (uint64_t hash : {0, 77}) {
    REQUIRE(cursor.seek(makeRecordKey(35, RECORD_DIR_ENTRY, hash), error));
    size_t count = 0;

    while (cursor.valid() &&
           cursor.key().major == makeRecordKey(35, RECORD_DIR_ENTRY).major) {
      uint32_t size;
      const uint8_t *key = cursor.keyData(size);
      REQUIRE(size == 14);
      CHECK_EQ(key[12], 'a' + count);
      count++;
      REQUIRE(cursor.next(error));
    }

    CHECK_EQ(count, 10u);
  }

  REQUIRE(cursor.seek(makeRecordKey(35, RECORD_DIR_ENTRY, 78), error));
  REQUIRE(cursor.valid());
  CHECK_EQ(cursor.key().major >> 4, 40u);
}

// Every index node names its first child again and again, which the order of
// keys that are all equal allows. The walk must end.
TEST("APFS index nodes that name one child many times") {
  built::Image::Options options;
  options.leafRecords = 1;
  options.fanout = 6;

  for (size_t i = 0; i < 37; i++)
    options.records.push_back(makeEntry(35, 77, std::to_string(i)));

  built::Image image(options);

  for (size_t node : image.nodes) {
    // The first nodes of the levels 0, 1 and 2.
    static const uint64_t First[] = {1, 38, 45};
    const uint8_t level = image.block(node)[34];

    for (size_t i = 0; level != 0 && i < image.block(node)[36]; i++)
      image.put64(node, image.valueOffset(node, i),
                  built::RootId + First[level - 1]);
  }

  // 2 * 6 * 6 = 72 ways to the first leaf.
  image.putSuperblocks64(40, 61);
  image.finish();
  CHECK_CONTAINS(failure(image), "more nodes than the container has blocks");
}

TEST("APFS damaged nodes are refused") {
  struct Case {
    const char *name;
    size_t offset; // in the leaf
    uint16_t value;
    const char *error;
  };
  // The first leaf has 4 records with 8 bytes in the table of contents each,
  // keys of 8 bytes and values of 4.
  static const Case Cases[] = {
      {"flag root", 32, 0x03, "flags of a node do not match"},
      {"flag leaf missing", 32, 0x00, "flags of a node do not match"},
      {"flag hashed", 32, 0x0a, "flags of a node do not match"},
      {"flag no header", 32, 0x12, "flags of a node do not match"},
      {"transient flag", 32, 0x8002, "unknown flags"},
      {"fixed sizes", 32, 0x06, "fixed sizes"},
      {"level", 34, 1, "flags of a node do not match"},
      {"no records", 36, 0, "without records"},
      {"more records than the table", 36, 5, "areas of a node"},
      {"2^16 records", 38, 1, "areas of a node"},
      {"table of contents behind the node", 40, 4090, "areas of a node"},
      {"table of contents too large", 42, 4090, "areas of a node"},
      {"free space behind the node", 44, 0xfff0, "areas of a node"},
      {"free space too large", 46, 0xfff0, "areas of a node"},
      {"key behind the keys", 56, 32, "outside of its node"},
      {"last key too long", 56 + 3 * 8 + 2, 9, "outside of its node"},
      {"key too short", 58, 7, "wrong size"},
      {"no value", 60, 0xffff, "without a value"},
      {"value in front of the values", 60, 17, "outside of its node"},
      {"value goes over the end", 62, 5, "outside of its node"},
      {"same key twice", 56 + 8, 0, "not in order"},
      {"keys in the wrong order", 56, 24, "not in order"},
  };
  built::Image::Options options;
  options.records = makeInodes(12);

  for (const Case &test : Cases) {
    ut::Context context(test.name);
    built::Image image(options);
    CHECK_EQ(failure(image), "");
    image.put16(built::RootNode + 1, test.offset, test.value);
    image.finish();
    CHECK_CONTAINS(failure(image), test.error);
  }
}

TEST("APFS keys that are too short for their type") {
  // A file extent needs its offset, an entry its hash, an attribute the
  // length of its name.
  for (unsigned type : {4u, 5u, 8u, 9u, 13u}) {
    ut::Context context(std::to_string(type));
    built::Image::Options options;
    options.records.push_back(built::makeRecord(3, type, util::Bytes(1)));
    CHECK_CONTAINS(failure(built::Image(options)), "wrong size");
  }
}

TEST("APFS nodes at the wrong place are refused") {
  built::Image::Options options;
  options.leafRecords = 2;
  options.records = makeInodes(12); // six leaves, two index nodes
  const size_t root = built::RootNode;
  const size_t leaf = root + 1;
  const size_t index = root + 7;

  {
    ut::Context context("another subtype");
    built::Image image(options);
    image.put32(leaf, 28, 0x0b);
    image.finish();
    CHECK_CONTAINS(failure(image), "another type of object");
  }
  {
    ut::Context context("the type of a root");
    built::Image image(options);
    image.put32(leaf, 24, 2);
    image.finish();
    CHECK_CONTAINS(failure(image), "another type of object");
  }
  {
    ut::Context context("another identifier");
    built::Image image(options);
    image.put64(leaf, 8, built::RootId + 2);
    image.finish();
    CHECK_CONTAINS(failure(image), "another object");
  }
  {
    ut::Context context("a later transaction");
    built::Image image(options);
    image.put64(leaf, 16, built::Transaction + 1);
    image.finish();
    CHECK_CONTAINS(failure(image), "newer than");
  }
  {
    ut::Context context("a wrong checksum");
    built::Image image(options);
    image.block(leaf)[4000] ^= 1;
    CHECK_CONTAINS(failure(image), "wrong checksum");
  }
  {
    ut::Context context("a leaf below the root");
    built::Image image(options);
    image.put64(root, image.valueOffset(root, 0), built::RootId + 1);
    image.finish();
    CHECK_CONTAINS(failure(image), "wrong level");
  }
  {
    ut::Context context("the root below itself");
    built::Image image(options);
    image.put64(root, image.valueOffset(root, 0), built::RootId);
    image.finish();
    CHECK_CONTAINS(failure(image), "another type of object");
  }
  {
    ut::Context context("two children exchanged");
    built::Image image(options);
    image.put64(index, image.valueOffset(index, 0), built::RootId + 2);
    image.put64(index, image.valueOffset(index, 1), built::RootId + 1);
    image.finish();
    CHECK_CONTAINS(failure(image), "keys of two nodes");
  }
  {
    ut::Context context("a leaf that starts before its key in the index");
    built::Image image(options);
    image.block(index)[image.keyOffset(index, 1)] = 35;
    image.finish();
    CHECK_CONTAINS(failure(image), "keys of two nodes");
  }
  {
    // The last leaf of the first index node reaches into the second one.
    ut::Context context("a leaf beyond the next index node");
    built::Image image(options);
    const size_t third = root + 3;
    image.block(third)[image.keyOffset(third, 1)] = 71;
    image.finish();
    CHECK_CONTAINS(failure(image), "keys of two nodes");
  }
  {
    ut::Context context("an object that is not in the map");
    built::Image image(options);
    image.put64(root, image.valueOffset(root, 0), 5000);
    image.finish();
    CHECK_CONTAINS(failure(image), "not in the object map");
  }
}

TEST("APFS root nodes with wrong information about the tree") {
  struct Case {
    const char *name;
    size_t offset; // from the start of the information
    uint32_t value;
    const char *error;
  };
  static const Case Cases[] = {
      {"physical", 0, 0x52, "flags do not match"},
      {"ephemeral", 0, 0x4a, "flags do not match"},
      {"hashed", 0, 0xc2, "unexpected hashes"},
      {"no header", 0, 0x142, "with a header"},
      {"unknown flag", 0, 0x242, "unknown flags"},
      {"node size", 4, 8192, "wrong size of a node"},
      {"key size", 8, 16, "wrong size of the keys"},
      {"value size", 12, 8192, "wrong size of the keys"},
  };
  built::Image::Options options;
  options.records = makeInodes(12);

  for (const Case &test : Cases) {
    ut::Context context(test.name);
    built::Image image(options);
    image.put32(built::RootNode, 4096 - 40 + test.offset, test.value);
    image.finish();
    CHECK_CONTAINS(failure(image), test.error);
  }

  built::Image image(options);
  image.put16(built::RootNode, 34, 16);
  image.finish();
  CHECK_CONTAINS(failure(image), "too many levels");
}

TEST("APFS node cache keeps to its limit and the newest nodes") {
  built::Image::Options options;
  options.records = makeInodes(4);
  const built::Image image(options);
  std::shared_ptr<Node> node = std::make_shared<Node>();
  NodeLayout layout;
  layout.format = KEY_RECORD_HASHED;
  std::string error;
  const auto start = image.data.begin() + built::RootNode * 4096;
  REQUIRE(node->parse(util::Bytes(start, start + 4096), layout, /*root=*/true,
                      error));

  NodeCache cache(3 * 4096 + 2000);
  const uint32_t first = cache.addTree();
  const uint32_t second = cache.addTree();
  CHECK(first != second);
  cache.insert(first, 1, node);
  cache.insert(second, 1, node);
  cache.insert(first, 2, node);
  CHECK(cache.find(first, 1) != nullptr);
  cache.insert(first, 3, node);
  CHECK(cache.usedBytes() <= 3 * 4096 + 2000);
  CHECK(cache.find(second, 1) == nullptr);
  CHECK(cache.find(first, 1) != nullptr);
  CHECK(cache.find(first, 2) != nullptr);
  CHECK(cache.find(first, 3) != nullptr);
  const size_t used = cache.usedBytes();
  cache.insert(first, 3, node);
  CHECK_EQ(cache.usedBytes(), used);

  NodeCache tiny(1);
  tiny.insert(1, 1, node);
  CHECK(tiny.find(1, 1) != nullptr);
  tiny.insert(1, 2, node);
  CHECK(tiny.find(1, 1) == nullptr);
  CHECK(tiny.find(1, 2) != nullptr);
}

TEST("APFS nodes of a sealed tree are checked against their hashes") {
  built::Image::Options options;
  options.sealed = true;
  options.leafRecords = 2;
  options.records = makeInodes(12);
  const size_t root = built::RootNode;
  const size_t leaf = root + 1;
  const size_t index = root + 7;
  CHECK_EQ(failure(built::Image(options)), "");

  // In the free space, where nothing but the hash sees it.
  for (size_t node : {root, leaf, index}) {
    ut::Context context(std::to_string(node));
    built::Image image(options);
    image.block(node)[2000] ^= 1;
    CHECK_CONTAINS(failure(image), "match its hash");
  }
  {
    ut::Context context("child 0");
    built::Image image(options);
    image.put64(index, image.valueOffset(index, 0), 0);
    image.finish();
    CHECK_CONTAINS(failure(image), "invalid number of a child");
  }
  {
    ut::Context context("child that overflows");
    built::Image image(options);
    image.put64(index, image.valueOffset(index, 0), ~0ull);
    image.finish();
    CHECK_CONTAINS(failure(image), "invalid number of a child");
  }
  {
    // The second record names a node that is in the cache with its right hash.
    ut::Context context("right node, wrong hash");
    built::Image image(options);
    image.put64(index, image.valueOffset(index, 1), 1);
    image.finish();
    CHECK_CONTAINS(failure(image), "match its hash");
  }
  {
    ut::Context context("tree without hashes");
    built::Image image(options);
    image.put32(root, 4096 - 40, 0x142);
    image.finish();
    CHECK_CONTAINS(failure(image), "it has no hashes");
  }
  {
    // An entry of the object map without the flag for the missing header.
    ut::Context context("header expected");
    built::Image image(options);
    const size_t map = built::VolumeMapTree;
    image.put32(map, image.valueOffset(map, 1), 0);
    image.finish();
    CHECK_CONTAINS(failure(image), "wrong checksum");
  }
  {
    ut::Context context("node with a valid header");
    built::Image image(options);
    const size_t map = built::VolumeMapTree;
    image.put32(map, image.valueOffset(map, 2), 0);
    image.put64(leaf, 8, built::RootId + 1);
    image.put32(leaf, 24, 3);
    image.put32(leaf, 28, 0x0e);
    built::Image::writeChecksum(image.block(leaf));
    image.finish();
    CHECK_CONTAINS(failure(image), "a node with a header in a tree");
  }
}
