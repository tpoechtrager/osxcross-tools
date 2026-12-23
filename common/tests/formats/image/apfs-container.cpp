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

// The checkpoints, object maps, volumes and data streams of an APFS container.

#include <cstring>
#include <random>

#include "common/formats/image/apfs/file-system.h"
#include "common/tests/harness/apfs-image.h"
#include "common/tests/harness/failing.h"
#include "common/tests/harness/mutate.h"
#include "test-framework/test.h"

namespace {

using namespace image::apfs;
namespace built = harness::apfs;

// Changes an image before its checksums are written.
typedef void (*Change)(built::Image &image);

built::Image::Options makeOptions(bool sealed = false) {
  built::Image::Options options;
  options.sealed = sealed;

  for (size_t i = 1; i <= 9; i++)
    options.records.push_back(built::makeRecord(10 * i, RECORD_INODE));

  return options;
}

built::Image makeImage(Change change, bool sealed = false) {
  built::Image image(makeOptions(sealed));
  change(image);
  image.finish();
  return image;
}

Result openContainer(const built::Image &image, std::string &error,
                     std::string *notice = nullptr,
                     VolumeInfo *volume = nullptr) {
  archive::MemorySource source(image.data);
  Container container;
  const Result result = container.open(source, error);

  if (notice != nullptr)
    *notice = container.notice();

  if (volume != nullptr && result == OPENED && !container.volumes().empty())
    *volume = container.volumes()[0];

  return result;
}

Result openVolume(const built::Image &image, std::string &error,
                  Seal *seal = nullptr) {
  archive::MemorySource source(image.data);
  Container container;
  const Result result = container.open(source, error);

  if (result != OPENED || container.volumes().empty())
    return result;

  FileSystem files;
  const Result opened = files.open(container, container.volumes()[0], error);

  if (seal != nullptr)
    *seal = files.seal();

  return opened;
}

// A plain or sealed volume whose stream 20 has the extents.
struct Streams {
  Streams(bool sealed, const std::vector<built::Image::Extent> &extents)
      : image(makeStreams(sealed, extents)), source(image.data) {
    std::string error;
    REQUIRE(container.open(source, error) == OPENED);
    REQUIRE(files.open(container, container.volumes()[0], error) == OPENED);
  }

  static built::Image::Options
  makeStreams(bool sealed, const std::vector<built::Image::Extent> &extents) {
    built::Image::Options options;
    options.sealed = sealed;
    options.records.push_back(built::makeRecord(10, RECORD_INODE));

    if (sealed) {
      options.extents = extents;
    } else {
      for (const built::Image::Extent &extent : extents) {
        util::Bytes value;
        built::appendLE(value, extent.length, 8);
        built::appendLE(value, extent.block, 8);
        built::appendLE(value, 0, 8);
        options.records.push_back(
            built::makeRecord(extent.stream, RECORD_FILE_EXTENT,
                              built::numberLE(extent.offset), value));
      }
    }

    options.records.push_back(built::makeRecord(90, RECORD_INODE));
    return options;
  }

  built::Image image;
  archive::MemorySource source;
  Container container;
  FileSystem files;
};

} // unnamed namespace

TEST("APFS container and its volume") {
  const built::Image image(makeOptions());
  archive::MemorySource source(image.data);
  CHECK(Container::detect(source));
  Container container;
  std::string error;
  REQUIRE(container.open(source, error) == OPENED);
  CHECK_EQ(container.notice(), "");
  CHECK_EQ(container.blockSize(), 4096u);
  CHECK_EQ(container.blockCount(), 96u);
  // The newest superblock is not the last one of the ring.
  CHECK_EQ(container.transaction(), 5u);
  REQUIRE(container.volumes().size() == 1);

  const VolumeInfo &info = container.volumes()[0];
  CHECK_EQ(info.unsupported, "");
  CHECK_EQ(info.index, 0u);
  CHECK_EQ(info.id, 1026u);
  CHECK_EQ(info.name, "Test");
  CHECK(!info.caseSensitive);
  CHECK(info.hashedNames);
  CHECK(!info.encrypted);
  CHECK(!info.sealed);
  CHECK_EQ(info.files, 11u);
  CHECK_EQ(info.directories, 12u);
  CHECK_EQ(info.symlinks, 13u);
  CHECK_EQ(info.others, 14u);
  CHECK_EQ(info.snapshots, 15u);
  CHECK_EQ(info.modified, 1700000000000000000ull);
}

TEST("APFS detection") {
  std::string error;
  util::Bytes empty;
  CHECK(!Container::detect(archive::MemorySource(empty)));
  CHECK(!Container::detect(archive::MemorySource(util::Bytes(100000))));

  built::Image image(makeOptions());
  image.block(0)[3000] ^= 1;
  CHECK(!Container::detect(archive::MemorySource(image.data)));
  CHECK(openContainer(image, error) == DAMAGED);
  CHECK_CONTAINS(error, "block 0 is damaged");

  for (uint32_t size : {0u, 2048u, 4095u, 6144u, 131072u}) {
    ut::Context context(std::to_string(size));
    built::Image wrong(makeOptions());
    wrong.put32(0, 36, size);
    built::Image::writeChecksum(wrong.block(0));
    CHECK(!Container::detect(archive::MemorySource(wrong.data)));
    CHECK(openContainer(wrong, error) == NOT_APFS);
  }
}

TEST("APFS container that is not supported") {
  struct Case {
    const char *error;
    Change change;
  };
  static const Case Cases[] = {
      {"Fusion", [](built::Image &i) { i.putSuperblocks64(64, 0x102); }},
      {"version 1", [](built::Image &i) { i.putSuperblocks64(64, 1); }},
      {"version 1", [](built::Image &i) { i.putSuperblocks64(64, 0); }},
      {"unknown incompatible",
       [](built::Image &i) { i.putSuperblocks64(64, 0x202); }},
      {"several parts",
       [](built::Image &i) { i.putSuperblocks64(104, 0x180000004ull); }},
      // Only the newest state; the older one must not be used instead.
      {"encryption of the object map",
       [](built::Image &i) { i.put32(built::MapNewest, 32, 2); }},
      {"unknown flags",
       [](built::Image &i) { i.put32(built::MapNewest, 32, 0x20); }},
      {"reverted", [](built::Image &i) { i.put64(built::MapNewest, 72, 3); }},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.error);
    std::string error;
    CHECK(openContainer(makeImage(test.change), error) == UNSUPPORTED);
    CHECK_CONTAINS(error, test.error);
  }
}

TEST("APFS older checkpoint") {
  struct Case {
    const char *name;
    const char *notice;
    Change change; // after the checksums were written
  };
  static const Case Cases[] = {
      {"superblock", "checkpoint at block 2 is damaged",
       [](built::Image &i) { i.block(built::SuperblockNewest)[3000] ^= 1; }},
      {"superblock that is gone", "checkpoint of transaction 5 is missing",
       [](built::Image &i) {
         memset(i.block(built::SuperblockNewest), 0, 4096);
       }},
      {"object map", "wrong checksum",
       [](built::Image &i) { i.block(built::MapNewest)[3000] ^= 1; }},
      {"tree of the object map", "wrong checksum",
       [](built::Image &i) { i.block(built::MapTreeNewest)[3000] ^= 1; }},
      {"volume", "volume superblock: wrong size",
       [](built::Image &i) {
         i.put32(built::MapTreeNewest,
                 i.valueOffset(built::MapTreeNewest, 0) + 0, 8);
         i.finish();
       }},
      {"container that is too large", "larger than the image",
       [](built::Image &i) {
         i.put64(built::SuperblockNewest, 40, built::BlockCount + 1);
         i.finish();
       }},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.name);
    built::Image image(makeOptions());
    test.change(image);
    std::string error;
    std::string notice;
    CHECK(openContainer(image, error, &notice) == OPENED);
    CHECK_CONTAINS(notice, test.notice);
    CHECK_CONTAINS(notice, "using the state of transaction 4");
    // And if that one is damaged, too, the message of the newest.
    image.block(built::MapOlder)[3000] ^= 1;

    if (openContainer(image, error, &notice) != DAMAGED)
      FAIL("a damaged container was opened");

    CHECK(!error.empty());
  }

  // A damaged old checkpoint next to a good new one is also reported: which
  // one was the newest is not known.
  built::Image image(makeOptions());
  image.block(built::SuperblockOlder)[3000] ^= 1;
  std::string error;
  std::string notice;
  CHECK(openContainer(image, error, &notice) == OPENED);
  CHECK_CONTAINS(notice, "using the state of transaction 5");
  image.block(built::SuperblockNewest)[3000] ^= 1;
  CHECK(openContainer(image, error) == DAMAGED);
  CHECK_CONTAINS(error, "no valid checkpoint");
}

TEST("APFS checkpoint area outside of the container") {
  struct Case {
    uint32_t count;
    uint64_t start;
  };
  static const Case Cases[] = {{0, 1},          {96, 1},         {4, 96},
                               {4, 93},         {0x7fffffff, 1}, {4, ~0ull},
                               {4, 1ull << 63}, {4, 1ull << 52}};

  for (const Case &test : Cases) {
    ut::Context context(std::to_string(test.count) + " " +
                        std::to_string(test.start));
    built::Image image(makeOptions());
    image.put32(0, 104, test.count);
    image.put64(0, 112, test.start);
    built::Image::writeChecksum(image.block(0));
    std::string error;
    CHECK(openContainer(image, error) == DAMAGED);
    CHECK_CONTAINS(error, "checkpoint area is outside");
  }
}

TEST("APFS object map entries that cannot be used") {
  struct Case {
    const char *error;
    size_t offset; // in the value
    uint64_t value;
  };
  // Flags and size are one number of 64 bits here.
  const uint64_t size = 4096ull << 32;
  const Case cases[] = {
      {"is deleted", 0, size | 1},
      {"is encrypted", 0, size | 4},
      {"unknown flags", 0, size | 0x20},
      {"outside of the container", 0, 0},
      {"outside of the container", 0, 100ull << 32},
      {"outside of the container", 0, 0xfffff000ull << 32},
      {"outside of the container", 8, built::BlockCount},
      {"outside of the container", 8, ~0ull},
      {"another type of object", 8, 1},
      {"wrong size of a node", 0, 8192ull << 32},
      {"a header in a tree", 0, size | 8},
  };

  for (const Case &test : cases) {
    ut::Context context(test.error);
    // The first entry of the map of the volume is the root of the tree.
    built::Image image(makeOptions());
    image.put64(built::VolumeMapTree,
                image.valueOffset(built::VolumeMapTree, 0) + test.offset,
                test.value);
    image.finish();
    std::string error;

    if (strcmp(test.error, "a header in a tree") == 0) {
      // Without a header there has to be a hash.
      CHECK(openVolume(image, error) == DAMAGED);
      CHECK_CONTAINS(error, "without a header and a hash");
    } else if (strcmp(test.error, "wrong size of a node") == 0) {
      // Nothing but the checksum over 8192 bytes shows it.
      CHECK(openVolume(image, error) == DAMAGED);
      CHECK_CONTAINS(error, "wrong checksum");
    } else {
      CHECK(openVolume(image, error) == DAMAGED);
      CHECK_CONTAINS(error, test.error);
    }
  }
}

TEST("APFS object map finds the newest state that is not too new") {
  built::Image image(makeOptions());
  // The entries of the volume: transactions 3 and 6. The container is at 5.
  archive::MemorySource source(image.data);
  ObjectReader reader;
  NodeCache cache;
  std::string error;
  bool unsupported = false;
  const struct {
    uint64_t transaction;
    uint64_t block; // 0: none
  } cases[] = {{3, built::VolumeBlock},
               {5, built::VolumeBlock},
               {6, built::DataBlock},
               {7, built::DataBlock}};

  for (const auto &test : cases) {
    ut::Context context(std::to_string(test.transaction));
    reader.init(source, 4096, built::BlockCount, test.transaction);
    ObjectMap map;
    // The map itself was written by transaction 3.
    REQUIRE(map.open(reader, cache, built::MapNewest, unsupported, error));
    MappedObject object;
    REQUIRE(map.find(built::VolumeId, object, error));
    CHECK_EQ(object.block, test.block);
    CHECK_EQ(object.size, 4096u);
    CHECK(!object.noHeader);
    CHECK(!map.find(built::VolumeId - 1, object, error));
    CHECK(!map.find(built::VolumeId + 1, object, error));
    CHECK_CONTAINS(error, "not in the object map");
  }

  // The only state of an object is newer.
  image.block(
      built::MapTreeNewest)[image.keyOffset(built::MapTreeNewest, 0) + 8] = 6;
  image.block(
      built::MapTreeNewest)[image.keyOffset(built::MapTreeNewest, 1) + 8] = 7;
  image.finish();
  std::string notice;
  CHECK(openContainer(image, error, &notice) == OPENED);
  CHECK_CONTAINS(notice, "object 1026 is not in the object map");
}

TEST("APFS volumes that cannot be read") {
  struct Case {
    const char *error;
    Change change;
  };
  static const Case Cases[] = {
      {"is encrypted",
       [](built::Image &i) { i.put64(built::VolumeBlock, 264, 8); }},
      {"encryption of the volume is being changed",
       [](built::Image &i) { i.put64(built::VolumeBlock, 976, 77); }},
      {"not restored completely",
       [](built::Image &i) { i.put64(built::VolumeBlock, 56, 0x11); }},
      {"unknown incompatible features (0x40)",
       [](built::Image &i) { i.put64(built::VolumeBlock, 56, 0x41); }},
      {"unknown incompatible features (0x8000000000000000)",
       [](built::Image &i) {
         i.put64(built::VolumeBlock, 56, 0x8000000000000001ull);
       }},
      {"to be reverted",
       [](built::Image &i) { i.put64(built::VolumeBlock, 160, 2); }},
      {"to be reverted",
       [](built::Image &i) { i.put64(built::VolumeBlock, 168, 2); }},
      {"uses the files of a snapshot",
       [](built::Image &i) { i.put64(built::VolumeBlock, 968, 2); }},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.error);
    const built::Image image = makeImage(test.change);
    std::string error;
    VolumeInfo info;
    // The container can still be shown.
    CHECK(openContainer(image, error, nullptr, &info) == OPENED);
    CHECK_EQ(info.name, "Test");
    CHECK_CONTAINS(info.unsupported, test.error);
    CHECK(openVolume(image, error) == UNSUPPORTED);
    CHECK_EQ(error, info.unsupported);
  }
}

TEST("APFS volume superblock that is damaged") {
  struct Case {
    const char *error;
    Change change;
  };
  static const Case Cases[] = {
      {"not a volume superblock",
       [](built::Image &i) { i.block(built::VolumeBlock)[32] = 'B'; }},
      {"another place",
       [](built::Image &i) { i.put32(built::VolumeBlock, 36, 1); }},
      {"no end",
       [](built::Image &i) {
         memset(i.block(built::VolumeBlock) + 704, 'a', 256);
       }},
      {"sealed only in part",
       [](built::Image &i) { i.put64(built::VolumeBlock, 1024, 7); }},
      {"sealed only in part",
       [](built::Image &i) { i.put64(built::VolumeBlock, 1032, 7); }},
      {"sealed only in part",
       [](built::Image &i) { i.put64(built::VolumeBlock, 56, 0x21); }},
      // A second volume in the list that is the first one again.
      {"another place",
       [](built::Image &i) { i.putSuperblocks64(192, built::VolumeId); }},
      {"another object",
       [](built::Image &i) { i.put64(built::VolumeBlock, 8, 1027); }},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.error);
    std::string error;
    CHECK(openContainer(makeImage(test.change), error) == DAMAGED);
    CHECK_CONTAINS(error, test.error);
  }
}

TEST("APFS names of the volume roles") {
  CHECK_EQ(volumeRoleName(0), "");
  CHECK_EQ(volumeRoleName(1), "System");
  CHECK_EQ(volumeRoleName(0x40), "Data");
  CHECK_EQ(volumeRoleName(0x10), "Preboot");
  CHECK_EQ(volumeRoleName(0x2c0), "Prelogin");
  CHECK_EQ(volumeRoleName(0x240), "Enterprise");
  CHECK_EQ(volumeRoleName(0x3000), "0x3000");
}

TEST("APFS seal") {
  std::string error;
  Seal seal;
  CHECK(openVolume(built::Image(makeOptions()), error, &seal) == OPENED);
  CHECK(!seal.sealed);

  const built::Image image(makeOptions(/*sealed=*/true));
  VolumeInfo info;
  CHECK(openContainer(image, error, nullptr, &info) == OPENED);
  CHECK(info.sealed);
  CHECK(info.caseSensitive);
  CHECK(info.hashedNames);
  CHECK(openVolume(image, error, &seal) == OPENED);
  CHECK(seal.sealed);
  CHECK(!seal.broken);
  CHECK(seal.algorithm == crypto::SHA256);
  const auto root = image.data.begin() + built::RootNode * 4096;
  CHECK(seal.rootHash ==
        crypto::hash(crypto::SHA256, util::Bytes(root, root + 4096)));

  const built::Image broken = makeImage(
      [](built::Image &i) {
        i.put32(built::Integrity, 36, 1);
        i.put64(built::Integrity, 48, 4);
      },
      /*sealed=*/true);
  CHECK(openVolume(broken, error, &seal) == OPENED);
  CHECK(seal.broken);
  CHECK_EQ(seal.brokenTransaction, 4u);

  built::Image changed(broken);
  changed.block(built::RootNode)[2000] ^= 1;
  CHECK(openVolume(changed, error) == DAMAGED);
  CHECK_CONTAINS(error, "the seal of the volume is broken");

  struct Case {
    Result result;
    const char *error;
    Change change;
  };
  static const Case Cases[] = {
      {UNSUPPORTED, "SHA-512/256",
       [](built::Image &i) { i.put32(built::Integrity, 40, 2); }},
      {UNSUPPORTED, "unknown hash",
       [](built::Image &i) { i.put32(built::Integrity, 40, 0); }},
      {UNSUPPORTED, "unknown hash",
       [](built::Image &i) { i.put32(built::Integrity, 40, 5); }},
      {UNSUPPORTED, "unknown version",
       [](built::Image &i) { i.put32(built::Integrity, 32, 3); }},
      {UNSUPPORTED, "unknown version",
       [](built::Image &i) { i.put32(built::Integrity, 32, 0); }},
      {UNSUPPORTED, "unknown version or flags",
       [](built::Image &i) { i.put32(built::Integrity, 36, 2); }},
      {DAMAGED, "root hash is outside",
       [](built::Image &i) { i.put32(built::Integrity, 44, 48); }},
      {DAMAGED, "root hash is outside",
       [](built::Image &i) { i.put32(built::Integrity, 44, 4065); }},
      {DAMAGED, "root hash is outside",
       [](built::Image &i) { i.put32(built::Integrity, 44, 0xffffffff); }},
      // The hash of SHA-384 has another size than the children have.
      {DAMAGED, "does not match its hash",
       [](built::Image &i) { i.put32(built::Integrity, 40, 3); }},
      {DAMAGED, "another type of object",
       [](built::Image &i) { i.put32(built::ExtentTree, 28, 0x0b); }},
  };

  for (const Case &test : Cases) {
    ut::Context context(test.error);
    CHECK(openVolume(makeImage(test.change, /*sealed=*/true), error) ==
          test.result);
    CHECK_CONTAINS(error, test.error);
  }
}

TEST("APFS extents of plain and sealed volumes") {
  const uint64_t block = built::DataBlock;

  for (bool sealed : {false, true}) {
    ut::Context context(sealed ? "sealed" : "plain");
    Streams streams(sealed, {{19, 0, 4096, block + 9},
                             {20, 0, 8192, block},
                             {20, 8192, 4096, block + 2}, // goes on
                             {20, 12288, 4096, 0},        // a hole
                             {20, 16384, 8192, 0},
                             {20, 24576, 4096, block + 1},
                             {21, 0, 4096, block + 8}});
    std::vector<Extent> extents;
    std::string error;
    REQUIRE(streams.files.findExtents(20, 28000, 3, extents, error));
    REQUIRE(extents.size() == 3);
    CHECK_EQ(extents[0].start, block);
    CHECK_EQ(extents[0].count, 3u);
    CHECK_EQ(extents[1].start, 0u);
    CHECK_EQ(extents[1].count, 3u);
    CHECK_EQ(extents[2].start, block + 1);
    CHECK_EQ(extents[2].count, 1u);

    // Every byte of data block n is n.
    util::Bytes expected(28000);

    for (size_t i = 0; i < expected.size(); i++) {
      static const uint8_t Blocks[] = {0, 1, 2, 0, 0, 0, 1};
      const size_t part = i / 4096;
      expected[i] = part >= 3 && part <= 5
                        ? 0
                        : static_cast<uint8_t>(block + Blocks[part]);
    }

    std::mt19937 random(1);

    for (size_t i = 0; i < 300; i++) {
      const size_t offset = i == 0 ? 0 : random() % 28001;
      const size_t size = i == 0 ? 28000 : random() % (28001 - offset);
      util::Bytes bytes(size + 1, 0xee);
      REQUIRE(
          streams.files.readStream(extents, offset, bytes.data(), size, error));
      CHECK_EQ(bytes[size], 0xee);
      bytes.resize(size);
      CHECK(bytes == util::Bytes(expected.begin() + offset,
                                 expected.begin() + offset + size));
    }

    uint8_t byte;
    CHECK(!streams.files.readStream(extents, 28672, &byte, 1, error));
    CHECK_CONTAINS(error, "not inside the data stream");
    CHECK(!streams.files.readStream(extents, ~0ull, &byte, 1, error));
    CHECK(streams.files.readStream(extents, 28671, &byte, 1, error));

    // Only as much as is asked for.
    REQUIRE(streams.files.findExtents(20, 1, 1, extents, error));
    CHECK_EQ(extents.size(), 1u);
    CHECK_EQ(extents[0].count, 2u);
    REQUIRE(streams.files.findExtents(20, 0, 0, extents, error));
    CHECK(extents.empty());
    CHECK(streams.files.findExtents(1000, 0, 0, extents, error));

    CHECK(!streams.files.findExtents(20, 28000, 2, extents, error));
    CHECK_CONTAINS(error, "too many extents");
    CHECK(!streams.files.findExtents(20, 28673, 9, extents, error));
    CHECK_CONTAINS(error, "end too early");
    CHECK(!streams.files.findExtents(22, 1, 9, extents, error));
    CHECK_CONTAINS(error, "end too early");
    CHECK(!streams.files.findExtents(20, ~0ull, 9, extents, error));
    CHECK(!streams.files.findExtents(~0ull, 1, 9, extents, error));
    CHECK_CONTAINS(error, "invalid size or number");
  }
}

TEST("APFS extents that are damaged") {
  const uint64_t block = built::DataBlock;
  const uint64_t end = built::BlockCount;
  struct Case {
    const char *error;
    std::vector<built::Image::Extent> extents;
  };
  const Case cases[] = {
      {"gap or overlap", {{20, 4096, 4096, block}}},
      {"gap or overlap", {{20, 0, 4096, block}, {20, 8192, 4096, block}}},
      {"gap or overlap", {{20, 0, 8192, block}, {20, 4096, 8192, block}}},
      {"gap or overlap", {{20, 0, 12288, block}, {20, 4096, 4096, block}}},
      {"invalid length", {{20, 0, 0, block}}},
      {"invalid length", {{20, 0, 4097, block}}},
      {"invalid length", {{20, 0, 100, 0}}},
      {"unknown flags", {{20, 0, 4096 | 1ull << 56, block}}},
      {"outside of the container", {{20, 0, 4096, end}}},
      {"outside of the container", {{20, 0, 8192, end - 1}}},
      {"outside of the container", {{20, 0, 4096, ~0ull}}},
      {"outside of the container", {{20, 0, (1ull << 56) - 4096, 1}}},
      {"outside of the container", {{20, 0, 8192, 1ull << 52}}},
  };

  for (const Case &test : cases) {
    for (bool sealed : {false, true}) {
      ut::Context context(std::string(test.error) +
                          (sealed ? " sealed" : " plain"));
      Streams streams(sealed, test.extents);
      std::vector<Extent> extents;
      std::string error;
      CHECK(!streams.files.findExtents(20, 12288, 100, extents, error));
      CHECK_CONTAINS(error, test.error);
    }
  }
}

TEST("APFS container with a source that fails") {
  for (bool sealed : {false, true}) {
    const built::Image image(makeOptions(sealed));
    archive::MemorySource memory(image.data);
    bool complete = false;

    for (size_t good = 0; good < 100 && !complete; good++) {
      ut::Context context(std::to_string(good));
      harness::FailingSource source(memory, good);
      Container container;
      FileSystem files;
      std::string error;

      if (container.open(source, error) == OPENED &&
          files.open(container, container.volumes()[0], error) == OPENED) {
        Cursor cursor(files.records());
        bool ok = cursor.seek(Key(), error);

        while (ok && cursor.valid())
          ok = cursor.next(error);

        complete = ok;
      }

      if (!complete)
        CHECK(!error.empty());
    }

    CHECK(complete);
  }
}

// Damage behind valid checksums and hashes: anything but a crash is fine.
TEST("APFS container with random damage") {
  std::mt19937 random(7);

  for (size_t round = 0; round < 600; round++) {
    built::Image::Options options = makeOptions((round & 1) != 0);
    options.extents.push_back(
        built::Image::Extent{20, 0, 8192, built::DataBlock});
    options.leafRecords = 2;
    built::Image image(options);
    const size_t blocks = built::RootNode + image.nodes.size();

    for (size_t i = random() % 4 + 1; i > 0; i--) {
      // The first and last bytes of a block have most of its meaning.
      const size_t offset =
          random() % 3 != 0 ? random() % 160 : 4095 - random() % 160;
      image.block(random() % blocks)[offset] = static_cast<uint8_t>(
          random() % 2 != 0 ? random() : 1u << random() % 8);
    }

    if (round % 5 != 0)
      image.finish();

    const util::Bytes data =
        round % 7 == 0 ? harness::mutateBytes(image.data, random) : image.data;
    archive::MemorySource source(data);
    Container container;
    std::string error;

    if (container.open(source, error) != OPENED) {
      CHECK(!error.empty());
      continue;
    }

    for (const VolumeInfo &info : container.volumes()) {
      FileSystem files;

      if (files.open(container, info, error) != OPENED) {
        CHECK(!error.empty());
        continue;
      }

      Cursor cursor(files.records());
      bool ok = cursor.seek(Key(), error);
      Key last;

      while (ok && cursor.valid()) {
        CHECK(!(cursor.key() < last));
        last = cursor.key();
        ok = cursor.next(error);
      }

      std::vector<Extent> extents;

      if (files.findExtents(20, 8192, 10, extents, error)) {
        uint8_t bytes[8192];
        CHECK(files.readStream(extents, 0, bytes, sizeof(bytes), error));
      }
    }
  }
}
