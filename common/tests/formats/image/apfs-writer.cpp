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

// The containers of the writer are read by apfs::Container and ApfsVolume and
// checked by scripts/apfs-check.py, which shares nothing with the writer.

#include "common/formats/image/apfs/apfs-writer.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/apfs/object.h"
#include "common/formats/image/apfs/volume.h"
#include "common/formats/image/gpt-writer.h"
#include "common/formats/image/udif-writer.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

using image::ApfsVolumeOptions;
using image::ApfsWriter;

namespace {

typedef std::vector<uint8_t> Bytes;

// Bytes that follow from their offset, of any size.
class PatternSource : public archive::Source {
public:
  explicit PatternSource(uint64_t length) : length(length) {}

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    for (size_t i = 0; i < count; ++i)
      buffer[i] = at(offset + i);

    return true;
  }

  static uint8_t at(uint64_t offset) {
    return static_cast<uint8_t>(offset * 31 + offset / 251 + (offset >> 32));
  }

private:
  uint64_t length;
};

class FailingSource : public archive::Source {
public:
  uint64_t size() const override { return 100000; }

  bool read(uint64_t, uint8_t *, size_t, std::string &error) const override {
    error = "the file is gone";
    return false;
  }
};

struct Input {
  Input() { add(0, "Test", image::VOLUME_FOLDER); }

  size_t add(size_t parent, const std::string &name,
             image::VolumeInputType type) {
    image::VolumeInputEntry entry;
    entry.parent = parent;
    entry.name = name;
    entry.type = type;
    entry.mode = type == image::VOLUME_FOLDER ? 0755 : 0644;
    entry.modificationTime = 1000000000;
    entries.push_back(entry);
    return entries.size() - 1;
  }

  size_t addFile(const std::string &name, uint64_t size) {
    const size_t index = add(0, name, image::VOLUME_FILE);
    entries[index].data = std::make_shared<PatternSource>(size);
    return index;
  }

  std::vector<image::VolumeInputEntry> entries;
};

ApfsVolumeOptions makeOptions(uint64_t sectors = 0) {
  ApfsVolumeOptions options;
  options.time = 1798000000;
  options.sectors = sectors;
  std::fill_n(options.containerUuid, 16, 0xff);
  std::fill_n(options.volumeUuid, 16, 0x11);
  return options;
}

std::string refusal(const Input &tree, const ApfsVolumeOptions &options) {
  ApfsWriter writer;
  std::string error;
  CHECK(!writer.build(tree.entries, options, error));
  return error;
}

Bytes readAt(const ApfsWriter &writer, uint64_t offset, size_t count) {
  Bytes bytes(count, 0xee);
  std::string error;
  REQUIRE(writer.read(offset, bytes.data(), count, error));
  return bytes;
}

uint64_t containerBlocks(const ApfsWriter &writer) {
  return util::readLE64(&readAt(writer, 0, 4096)[40]);
}

uint64_t usedBytes(const ApfsWriter &writer) {
  const image::DiskVolume volume = writer.getDiskVolume();

  // A full container has no free range.
  if (volume.freeRanges.empty())
    return writer.size();

  REQUIRE(volume.freeRanges.size() == 1);
  CHECK_EQ(volume.freeRanges[0].end, writer.size());
  return volume.freeRanges[0].begin;
}

typedef std::map<uint64_t, Bytes> Blocks;

// The blocks before the free range that are not zero.
Blocks getBlocks(const ApfsWriter &writer) {
  const uint64_t used = usedBytes(writer);
  Blocks blocks;

  for (uint64_t at = 0; at < used; at += 1 << 20) {
    const size_t length =
        static_cast<size_t>(std::min<uint64_t>(1 << 20, used - at));
    const Bytes part = readAt(writer, at, length);

    for (size_t block = 0; block < part.size(); block += 4096) {
      const Bytes bytes(part.begin() + block, part.begin() + block + 4096);

      if (bytes != Bytes(4096))
        blocks[(at + block) / 4096] = bytes;
    }
  }

  return blocks;
}

ut::RunResult runCheck(const Blocks &blocks) {
  Bytes file;

  for (const Blocks::value_type &block : blocks) {
    uint8_t number[8];
    util::writeLE64(number, block.first);
    file.insert(file.end(), number, number + 8);
    file.insert(file.end(), block.second.begin(), block.second.end());
  }

  const std::string path = ut::tmpDir() + "/container.blocks";
  REQUIRE(platform::writeFile(path, file));
  return ut::runProcess({harness::requirePython(), "-I",
                         UT_COMMON_DIR "/tests/scripts/apfs-check.py",
                         "--blocks", path},
                        {});
}

void checkContainer(const ApfsWriter &writer) {
  const ut::RunResult result = runCheck(getBlocks(writer));
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}

// Writes the checksum of a changed block again.
void seal(Bytes &block) {
  util::writeLE64(block.data(),
                  image::apfs::computeChecksum(block.data(), block.size()));
}

// The message of the checker for blocks that were changed.
std::string problem(Blocks blocks, const std::function<void(Blocks &)> &edit) {
  edit(blocks);
  const ut::RunResult result = runCheck(blocks);
  CHECK_EQ(result.exitCode, 1);
  return result.err;
}

// The first block with this object type and subtype that 'accept' takes.
Bytes &findObject(Blocks &blocks, uint32_t type, uint32_t subtype,
                  const std::function<bool(const Bytes &)> &accept =
                      [](const Bytes &) { return true; }) {
  for (Blocks::value_type &block : blocks) {
    if ((util::readLE32(&block.second[24]) & 0xffff) == type &&
        util::readLE32(&block.second[28]) == subtype && accept(block.second))
      return block.second;
  }

  FAIL("no such object");
}

// The offsets of the key and value of record 'index' of a node.
struct Entry {
  size_t key;
  size_t keySize;
  size_t value;
};

Entry entryOf(const Bytes &node, size_t index) {
  const bool root = (util::readLE16(&node[32]) & 1) != 0;
  const bool fixed = (util::readLE16(&node[32]) & 4) != 0;
  const size_t table = 56 + util::readLE16(&node[40]);
  const size_t keys = table + util::readLE16(&node[42]);
  const uint8_t *toc = &node[table + index * (fixed ? 4 : 8)];
  Entry entry;
  entry.key = keys + util::readLE16(toc);
  entry.keySize = fixed ? 16 : util::readLE16(toc + 2);
  entry.value = 4096 - (root ? 40 : 0) - util::readLE16(toc + (fixed ? 2 : 4));
  return entry;
}

// The values of the file-system records of one type in the leaves, with the
// blocks they are in.
std::vector<std::pair<Bytes *, size_t> > findRecords(Blocks &blocks,
                                                     unsigned type) {
  std::vector<std::pair<Bytes *, size_t> > found;

  for (Blocks::value_type &block : blocks) {
    Bytes &node = block.second;

    if (util::readLE32(&node[28]) != image::apfs::OBJECT_FS_TREE ||
        util::readLE16(&node[34]) != 0)
      continue;

    for (uint32_t i = 0; i < util::readLE32(&node[36]); ++i) {
      const Entry entry = entryOf(node, i);

      if (util::readLE64(&node[entry.key]) >> 60 == type)
        found.push_back(std::make_pair(&node, entry.value));
    }
  }

  return found;
}

class Collect : public image::VolumeVisitor {
public:
  Action entry(const image::VolumeEntry &entry) override {
    entries[entry.path] = entry;
    return CONTINUE;
  }

  std::map<std::string, image::VolumeEntry> entries;
};

} // unnamed namespace

TEST("ApfsVolume reads a container of ApfsWriter") {
  Input tree;
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER);
  const size_t large = tree.add(folder, "large", image::VOLUME_FILE);
  tree.entries[large].data = std::make_shared<PatternSource>(3000000);
  tree.addFile("small", 17);
  tree.addFile("empty", 0);
  const size_t link = tree.add(0, "link", image::VOLUME_SYMLINK);
  tree.entries[link].target = "folder/large";
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));

  const uint64_t blocks = writer.size() / 4096;
  CHECK_EQ(writer.size() % (256 * 4096), 0u);
  CHECK_EQ(containerBlocks(writer), blocks);
  CHECK(blocks - usedBytes(writer) / 4096 >= 2560);
  checkContainer(writer);

  const image::DiskVolume disk = writer.getDiskVolume();
  CHECK_EQ(disk.contents, &writer);
  CHECK_EQ(disk.partitionType, "7c3457ef-0000-11aa-aa11-00306543ecac");
  CHECK_EQ(disk.udifType, "Apple_APFS");

  image::apfs::Container container;
  REQUIRE(container.open(writer, error) == image::apfs::OPENED);
  REQUIRE(container.volumes().size() == 1);
  const image::apfs::VolumeInfo &info = container.volumes()[0];
  CHECK_EQ(info.name, "Test");
  // The version and variant bits of a random UUID.
  CHECK_EQ(info.uuid[6], 0x41);
  CHECK_EQ(info.uuid[8], 0x91);
  const Bytes superblock = readAt(writer, 0, 4096);
  CHECK_EQ(superblock[72 + 6], 0x4f);
  CHECK_EQ(superblock[72 + 8], 0xbf);

  image::apfs::ApfsVolume volume;
  REQUIRE(volume.open(container, info, error) == image::apfs::OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  CHECK_EQ(found.entries.size(), 5u);
  const image::VolumeEntry &file = found.entries["folder/large"];
  REQUIRE(file.size == 3000000);
  Bytes content(3000000);
  REQUIRE(volume.readFile(file, 0, content.data(), content.size(), error));
  Bytes expected(3000000);
  REQUIRE(PatternSource(3000000).read(0, expected.data(), expected.size(),
                                      error));
  CHECK(content == expected);

  // Reads that start and end anywhere give the same bytes.
  const Bytes whole = readAt(writer, 0, static_cast<size_t>(usedBytes(writer)));

  for (size_t at = 4000; at + 10000 < whole.size(); at += 65537) {
    CHECK(readAt(writer, at, 10000) ==
          Bytes(whole.begin() + at, whole.begin() + at + 10000));
  }

  Bytes byte(1);
  CHECK(!writer.read(writer.size(), byte.data(), 1, error));

  // The same input gives the same container.
  ApfsWriter again;
  REQUIRE(again.build(tree.entries, makeOptions(), error));
  CHECK_EQ(again.size(), writer.size());
  CHECK(readAt(again, 0, whole.size()) == whole);
}

TEST("the default size of an APFS container") {
  // The first size that the free space asks for gives larger areas, which
  // leave less than 10 MiB free.
  Input tree;
  tree.addFile("data", 2200 * 4096);
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));
  CHECK_EQ(containerBlocks(writer), 5120u);
  CHECK(5120 - usedBytes(writer) / 4096 >= 2560);
  checkContainer(writer);

  Input large;
  large.addFile("data", uint64_t(1) << 30);
  REQUIRE(writer.build(large.entries, makeOptions(), error));
  const uint64_t blocks = containerBlocks(writer);
  const uint64_t used = usedBytes(writer) / 4096;
  CHECK_EQ(blocks % 256, 0u);
  CHECK(blocks - used >= (used + 9) / 10);
  CHECK(blocks - used < (used + 9) / 10 + 512);
}

TEST("an APFS container of a given size") {
  Input tree;
  tree.addFile("data", 100000);
  ApfsWriter writer;
  std::string error;

  // The smallest container that holds it, and one block less.
  uint64_t blocks = 100;

  while (!writer.build(tree.entries, makeOptions(blocks * 8), error)) {
    REQUIRE(error == "No space left on device" && blocks < 1000);
    ++blocks;
  }

  CHECK_EQ(containerBlocks(writer), blocks);
  CHECK_EQ(writer.size(), blocks * 4096);
  checkContainer(writer);
  CHECK_EQ(refusal(tree, makeOptions(blocks * 8 - 1)),
           "No space left on device");

  for (uint64_t rest = 1; rest < 8; ++rest) {
    ut::Context context(std::to_string(rest) + " sectors more");
    REQUIRE(writer.build(tree.entries, makeOptions(8000 + rest), error));
    CHECK_EQ(writer.size(), (8000 + rest) * 512);
    CHECK_EQ(containerBlocks(writer), 1000u);
    CHECK(readAt(writer, 1000 * 4096, rest * 512) == Bytes(rest * 512));
    CHECK_EQ(writer.getDiskVolume().freeRanges.back().end, writer.size());
  }

  CHECK_EQ(refusal(Input(), makeOptions(1)), "No space left on device");
  CHECK_EQ(refusal(Input(), makeOptions(7)), "No space left on device");
}

TEST("APFS containers up to 2 TiB") {
  const uint64_t sectors = uint64_t(1) << 32;
  Input tree;
  tree.addFile("small", 1);
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(sectors), error));
  CHECK_EQ(writer.size(), sectors * 512);
  checkContainer(writer);
  CHECK(readAt(writer, writer.size() - 4096, 4096) == Bytes(4096));
  CHECK_CONTAINS(refusal(tree, makeOptions(sectors + 8)), "above 2 TiB");

  Input large;
  large.addFile("large", uint64_t(1) << 41);
  CHECK_CONTAINS(refusal(large, makeOptions()), "above 2 TiB");
}

TEST("APFS file data behind 4 GiB") {
  Input tree;
  const uint64_t size = (uint64_t(1) << 32) + 100000;
  tree.addFile("large", size);
  tree.addFile("next", 5000);
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));

  image::apfs::Container container;
  REQUIRE(container.open(writer, error) == image::apfs::OPENED);
  image::apfs::ApfsVolume volume;
  REQUIRE(volume.open(container, container.volumes()[0], error) ==
          image::apfs::OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  CHECK_EQ(found.entries["large"].size, size);
  Bytes content(8192);
  const uint64_t at = (uint64_t(1) << 32) - 4096;
  REQUIRE(volume.readFile(found.entries["large"], at, content.data(),
                          content.size(), error));

  for (size_t i = 0; i < content.size(); ++i)
    REQUIRE(content[i] == PatternSource::at(at + i));

  content.resize(5000);
  REQUIRE(volume.readFile(found.entries["next"], 0, content.data(),
                          content.size(), error));
  CHECK_EQ(content[4999], PatternSource::at(4999));
}

TEST("what ApfsWriter passes on") {
  Input tree;
  const size_t index = tree.add(0, "gone", image::VOLUME_FILE);
  tree.entries[index].data = std::make_shared<FailingSource>();
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));
  Bytes content(static_cast<size_t>(usedBytes(writer)));
  CHECK(!writer.read(0, content.data(), content.size(), error));
  CHECK_EQ(error, "the file is gone");

  ApfsVolumeOptions options = makeOptions();
  options.metadataLimit = 5000;
  CHECK_CONTAINS(refusal(Input(), options), "bytes of memory");

  // The records and nodes count, too: 1000 empty files need more than their
  // entries do.
  Input many;

  for (int i = 0; i < 1000; ++i)
    many.addFile(std::to_string(i), 0);

  options.metadataLimit = 600000;
  CHECK_CONTAINS(refusal(many, options), "bytes of memory");
  options.metadataLimit = 2000000;
  CHECK(writer.build(many.entries, options, error));
}

TEST("an image of an APFS container does not depend on the threads") {
  Input tree;
  tree.addFile("data", 5000000);
  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));
  image::Disk disk;
  REQUIRE(image::layOutDisk(writer.getDiskVolume(), image::LAYOUT_GPT, 0,
                            image::GptIds(), disk, error));
  Bytes images[2];

  for (int i = 0; i < 2; ++i) {
    image::UdifWriterOptions options;
    options.compression = image::UDIF_ZLIB;
    options.threads = i == 0 ? 1 : 8;
    compress::MemorySink sink;
    REQUIRE(image::writeUdif(disk, options, sink, error));
    images[i] = sink.bytes;
  }

  CHECK(images[0] == images[1]);
}

TEST("APFS check: damaged volumes") {
  Input tree;
  tree.addFile("first", 5000);
  tree.addFile("second", 5000);

  for (int i = 0; i < 200; ++i)
    tree.addFile("f" + std::to_string(i), 0);

  ApfsWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, makeOptions(), error));
  const Blocks blocks = getBlocks(writer);
  CHECK_EQ(runCheck(blocks).exitCode, 0);

  const auto inSuperblock = [&](size_t offset, uint8_t value) {
    return problem(blocks, [&](Blocks &changed) {
      Bytes &superblock =
          findObject(changed, image::apfs::OBJECT_VOLUME, 0);
      superblock[offset] = value;
      seal(superblock);
    });
  };

  CHECK_CONTAINS(inSuperblock(32, 0), "the magic of the volume superblock");
  CHECK_CONTAINS(inSuperblock(56, 3), "incompatible features");
  CHECK_CONTAINS(inSuperblock(184, 200),
                 "the number of files, folders and symbolic links");
  CHECK_CONTAINS(inSuperblock(88, 1), "the allocated blocks of the volume");

  // The one entry of the object map of the container, flags and size.
  for (const size_t offset : {0, 4}) {
    CHECK_CONTAINS(
        problem(blocks,
                [&](Blocks &changed) {
                  Bytes &node = findObject(changed, image::apfs::OBJECT_BTREE,
                                           image::apfs::OBJECT_MAP);
                  node[entryOf(node, 0).value + offset] ^= 1;
                  seal(node);
                }),
        "the flags and size of an entry");
  }

  // Two records of a leaf in the wrong order.
  CHECK_CONTAINS(
      problem(blocks,
              [](Blocks &changed) {
                Bytes &node = findObject(
                    changed, image::apfs::OBJECT_BTREE_NODE,
                    image::apfs::OBJECT_FS_TREE, [](const Bytes &leaf) {
                      return util::readLE16(&leaf[34]) == 0;
                    });
                const size_t table = 56 + util::readLE16(&node[40]);
                std::swap_ranges(node.begin() + table + 8,
                                 node.begin() + table + 16,
                                 node.begin() + table + 16);
                seal(node);
              }),
      "not in order");

  // An index key that is not the first key of its node.
  CHECK_CONTAINS(
      problem(blocks,
              [](Blocks &changed) {
                Bytes &node = findObject(changed, image::apfs::OBJECT_BTREE,
                                         image::apfs::OBJECT_FS_TREE);
                REQUIRE(util::readLE16(&node[34]) != 0);
                const Entry entry = entryOf(node, 1);
                ++node[entry.key + entry.keySize - 2];
                seal(node);
              }),
      "an index key");

  // Two files with each other's blocks.
  CHECK_CONTAINS(
      problem(blocks,
              [](Blocks &changed) {
                auto extents = findRecords(changed, 8);
                REQUIRE(extents.size() == 2);
                std::swap_ranges(
                    extents[0].first->begin() + extents[0].second + 8,
                    extents[0].first->begin() + extents[0].second + 16,
                    extents[1].first->begin() + extents[1].second + 8);
                seal(*extents[0].first);
                seal(*extents[1].first);
              }),
      "the length, owner and reference count of the extent");
}
