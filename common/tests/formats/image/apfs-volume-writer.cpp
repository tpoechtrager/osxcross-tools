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

// The volumes of the writer are read by apfs::Container and ApfsVolume, in a
// container that has only what that reader looks at, and their records are
// read from the nodes of the file-system tree.

#include "common/formats/image/apfs/volume-writer.h"

#include <algorithm>
#include <map>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/apfs/names.h"
#include "common/formats/image/apfs/node.h"
#include "common/formats/image/apfs/records.h"
#include "common/formats/image/apfs/volume.h"
#include "test-framework/test.h"

using namespace image::apfs;

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes pattern(size_t size) {
  Bytes bytes(size);

  for (size_t i = 0; i < size; ++i)
    bytes[i] = static_cast<uint8_t>(i * 31 + i / 251);

  return bytes;
}

std::shared_ptr<const archive::Source> source(const Bytes &bytes) {
  return std::make_shared<archive::BufferSource>(bytes);
}

struct Input {
  explicit Input(const std::string &volumeName) {
    add(0, volumeName, image::VOLUME_FOLDER, 0755);
  }

  size_t add(size_t parent, const std::string &name,
             image::VolumeInputType type, unsigned mode) {
    image::VolumeInputEntry entry;
    entry.parent = parent;
    entry.name = name;
    entry.type = type;
    entry.mode = mode;
    entry.uid = 501;
    entry.gid = 20;
    entry.modificationTime = 1000000000;
    entry.modificationNanoseconds = 123456789;
    entries.push_back(entry);
    return entries.size() - 1;
  }

  size_t addFile(size_t parent, const std::string &name, const Bytes &content,
                 unsigned mode = 0644) {
    const size_t index = add(parent, name, image::VOLUME_FILE, mode);
    entries[index].data = source(content);
    return index;
  }

  size_t addSymlink(size_t parent, const std::string &name,
                    const std::string &target) {
    const size_t index = add(parent, name, image::VOLUME_SYMLINK, 0700);
    entries[index].target = target;
    return index;
  }

  size_t addLink(size_t parent, const std::string &name, size_t target) {
    const size_t index = add(parent, name, image::VOLUME_FILE, 0);
    entries[index].hardLinkOf = target;
    return index;
  }

  void addAttribute(size_t index, const std::string &name,
                    const Bytes &value) {
    const image::VolumeInputAttribute attribute = {name, source(value)};
    entries[index].attributes.push_back(attribute);
  }

  std::vector<image::VolumeInputEntry> entries;
};

VolumeSettings settings(bool caseSensitive = false) {
  VolumeSettings result;
  result.time = 1798000000;
  result.caseSensitive = caseSensitive;
  result.metadataLimit = 1ull << 30;

  for (int i = 0; i < 16; ++i)
    result.uuid[i] = static_cast<uint8_t>(0xa0 + i);

  return result;
}

const uint64_t FirstBlock = 2;

// A container with a superblock in block 0, its copy in the descriptor area
// (block 1) and the volume from FirstBlock on.
class Image : public archive::Source {
public:
  Image(const VolumeBlocks &volume, uint64_t metadataBlocks,
        uint64_t dataBlocks)
      : total(FirstBlock + metadataBlocks + dataBlocks) {
    CHECK_EQ(volume.blocks.size(), metadataBlocks);

    for (const Block &block : volume.blocks) {
      CHECK(block.number >= FirstBlock &&
            block.number < FirstBlock + metadataBlocks);
      CHECK_EQ(block.data.size(), size_t(WriterBlockSize));
      blocks[block.number] = block.data;
    }

    for (const DataExtent &extent : volume.data) {
      Bytes content(static_cast<size_t>(extent.size));
      std::string error;
      REQUIRE(extent.source->read(0, content.data(), content.size(), error));

      for (size_t at = 0; at < content.size(); at += WriterBlockSize) {
        Bytes block(content.begin() + at,
                    content.begin() +
                        std::min<size_t>(at + WriterBlockSize, content.size()));
        block.resize(WriterBlockSize);
        const uint64_t number = extent.block + at / WriterBlockSize;
        CHECK(blocks.count(number) == 0);
        CHECK(number >= FirstBlock + metadataBlocks && number < total);
        blocks[number] = block;
      }
    }

    Bytes super(WriterBlockSize);
    std::copy_n("NXSB", 4, super.begin() + 32);
    util::writeLE32(&super[36], WriterBlockSize);
    util::writeLE64(&super[40], total);
    util::writeLE64(&super[64], 2); // version 2
    util::writeLE64(&super[88], volume.nextObjectId);
    util::writeLE64(&super[96], WriterTransaction + 1);
    util::writeLE32(&super[104], 1); // blocks of the descriptor area
    util::writeLE64(&super[112], 1);
    util::writeLE64(&super[160], volume.objectMapBlock);
    util::writeLE64(&super[184], VolumeSuperblockId);
    finishObject(super.data(), super.size(), ContainerSuperblockId,
                 StorageEphemeral | OBJECT_SUPERBLOCK, 0);
    blocks[0] = super;
    blocks[1] = super;
  }

  uint64_t size() const override { return total * WriterBlockSize; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    for (size_t i = 0; i < count; ++i) {
      const auto found = blocks.find((offset + i) / WriterBlockSize);
      buffer[i] = found == blocks.end()
                      ? 0
                      : found->second[(offset + i) % WriterBlockSize];
    }

    return true;
  }

  uint64_t total;
  std::map<uint64_t, Bytes> blocks;
};

class Collect : public image::VolumeVisitor {
public:
  Action entry(const image::VolumeEntry &entry) override {
    entries[entry.path] = entry;
    return CONTINUE;
  }

  std::map<std::string, image::VolumeEntry> entries;
};

// A record of the file-system tree.
struct Leaf {
  uint64_t id;
  uint32_t type;
  Bytes key;
  Bytes value;
};

struct Built {
  VolumeBlocks volume;
  uint64_t metadataBlocks;
  uint64_t dataBlocks;
};

Built build(const Input &tree, const VolumeSettings &volumeSettings) {
  VolumeWriter writer;
  std::string error;
  REQUIRE(writer.prepare(tree.entries, volumeSettings, error));
  Built built;
  built.metadataBlocks = writer.getMetadataBlocks();
  built.dataBlocks = writer.getDataBlocks();
  REQUIRE(writer.build(FirstBlock, built.volume, error));
  return built;
}

std::string refusal(const Input &tree,
                    const VolumeSettings &volumeSettings = settings()) {
  VolumeWriter writer;
  std::string error;
  CHECK(!writer.prepare(tree.entries, volumeSettings, error));
  return error;
}

// Whether the key 'a' is before 'b' in a file-system tree of macOS: object,
// type, then what the type adds. Of a directory entry that is the hash of the
// name and then its bytes; the length that is stored with the hash does not
// count.
bool keyBefore(const Bytes &a, const Bytes &b) {
  const uint64_t first = util::readLE64(a.data());
  const uint64_t second = util::readLE64(b.data());

  if ((first & RecordIdMask) != (second & RecordIdMask))
    return (first & RecordIdMask) < (second & RecordIdMask);

  if (first != second)
    return first < second;

  const auto name = [](const Bytes &key, size_t at) {
    return std::string(key.begin() + at, key.end() - 1);
  };

  switch (first >> 60) {
  case RECORD_DIR_ENTRY: {
    const uint32_t hashA = util::readLE32(&a[8]) >> 10;
    const uint32_t hashB = util::readLE32(&b[8]) >> 10;
    return hashA != hashB ? hashA < hashB : name(a, 12) < name(b, 12);
  }
  case RECORD_XATTR:
    return name(a, 10) < name(b, 10);
  case RECORD_SIBLING_LINK:
  case RECORD_FILE_EXTENT:
    return util::readLE64(&a[8]) < util::readLE64(&b[8]);
  default:
    return false;
  }
}

// The records of the file-system tree in the order of the tree, and the number
// of its levels. The keys of all nodes must be in that order.
std::vector<Leaf> readRecords(const Built &built, uint32_t *levels = nullptr) {
  std::map<uint64_t, const Bytes *> nodes;

  for (const Block &block : built.volume.blocks) {
    const ObjectHeader header = parseObjectHeader(block.data.data());
    CHECK_EQ(header.checksum,
             computeChecksum(block.data.data(), block.data.size()));

    if (header.subtype == OBJECT_FS_TREE)
      nodes[header.id] = &block.data;
  }

  std::vector<Leaf> records;
  NodeLayout layout;
  layout.format = KEY_RECORD_HASHED;
  // The nodes to visit, with the key that the node above has for them.
  std::vector<std::pair<uint64_t, Bytes> > pending(
      1, std::make_pair(FsTreeRootId, Bytes()));

  while (!pending.empty()) {
    const std::pair<uint64_t, Bytes> next = pending.back();
    pending.pop_back();
    REQUIRE(nodes.count(next.first) == 1);
    Node node;
    std::string error;
    const bool root = next.second.empty();
    REQUIRE(node.parse(Bytes(*nodes[next.first]), layout, root, error));

    if (root && levels)
      *levels = node.level() + 1;

    for (uint32_t i = 0; i < node.count(); ++i) {
      uint32_t keySize;
      uint32_t valueSize;
      const uint8_t *key = node.keyData(i, keySize);
      const uint8_t *value = node.valueData(i, valueSize);
      const Bytes bytes(key, key + keySize);

      if (i == 0 && !root)
        CHECK(bytes == next.second);

      if (node.level() != 0)
        continue;

      const uint64_t first = util::readLE64(key);

      if (!records.empty())
        CHECK(keyBefore(records.back().key, bytes));

      records.push_back(Leaf{first & RecordIdMask,
                             static_cast<uint32_t>(first >> 60),
                             Bytes(key, key + keySize),
                             Bytes(value, value + valueSize)});
    }

    // From the last child, so that the first one is visited next.
    for (uint32_t i = node.level() != 0 ? node.count() : 0; i > 0; --i) {
      uint32_t size;
      uint32_t keySize;
      const uint8_t *key = node.keyData(i - 1, keySize);
      pending.push_back(
          std::make_pair(util::readLE64(node.valueData(i - 1, size)),
                         Bytes(key, key + keySize)));
    }
  }

  return records;
}

std::vector<Leaf> find(const std::vector<Leaf> &records, uint64_t id,
                       RecordType type) {
  std::vector<Leaf> found;

  for (const Leaf &record : records) {
    if (record.id == id && record.type == static_cast<uint32_t>(type))
      found.push_back(record);
  }

  return found;
}

std::string nameOf(const Leaf &entry) {
  return std::string(entry.key.begin() + 12, entry.key.end() - 1);
}

// The identifier of the entry 'name' of the folder 'parent'.
uint64_t lookUp(const std::vector<Leaf> &records, uint64_t parent,
                const std::string &name) {
  for (const Leaf &record : find(records, parent, RECORD_DIR_ENTRY)) {
    if (nameOf(record) == name)
      return util::readLE64(record.value.data());
  }

  REQUIRE(false);
  return 0;
}

struct Attribute {
  uint16_t flags;
  Bytes data;
};

std::map<std::string, Attribute> attributesOf(const std::vector<Leaf> &records,
                                              uint64_t id) {
  std::map<std::string, Attribute> attributes;

  for (const Leaf &record : find(records, id, RECORD_XATTR)) {
    const std::string name(record.key.begin() + 10, record.key.end() - 1);
    attributes[name] =
        Attribute{util::readLE16(record.value.data()),
                  Bytes(record.value.begin() + 4, record.value.end())};
  }

  return attributes;
}

// The content of the data stream of an attribute.
Bytes readStream(const Image &image, const std::vector<Leaf> &records,
                 const Attribute &attribute) {
  const uint64_t stream = util::readLE64(attribute.data.data());
  Bytes content(static_cast<size_t>(util::readLE64(&attribute.data[8])));
  const std::vector<Leaf> extents = find(records, stream, RECORD_FILE_EXTENT);
  REQUIRE(extents.size() == 1);
  CHECK_EQ(util::readLE64(extents[0].value.data()),
           (content.size() + 4095) / 4096 * 4096);
  std::string error;
  REQUIRE(image.read(util::readLE64(&extents[0].value[8]) * 4096,
                     content.data(), content.size(), error));
  return content;
}

} // unnamed namespace

TEST("ApfsVolume reads a written APFS volume") {
  Input tree("Read back");
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 01700);
  tree.addFile(folder, "small", pattern(10));
  const size_t large =
      tree.addFile(folder, "large", pattern(100000), 04755);
  tree.addFile(folder, "empty", Bytes(), 0600);
  tree.addSymlink(0, "link", "folder/small");
  tree.addSymlink(0, "long", std::string(MaxSymlinkTargetBytes, 't'));
  tree.addLink(0, "large2", large);
  tree.addFile(0, "a:b", pattern(1));
  tree.addFile(0, "\303\251", pattern(2));
  const size_t fork = tree.addFile(0, "fork", pattern(4096));
  tree.entries[fork].resourceFork = source(pattern(5000));

  const Built built = build(tree, settings());
  CHECK_EQ(built.dataBlocks, 1u + 25 + 1 + 1 + 1 + 2);
  const Image image(built.volume, built.metadataBlocks, built.dataBlocks);
  Container container;
  std::string error;
  REQUIRE(container.open(image, error) == OPENED);
  REQUIRE(container.volumes().size() == 1);
  const VolumeInfo &info = container.volumes()[0];
  CHECK_EQ(info.unsupported, "");
  CHECK_EQ(info.name, "Read back");
  CHECK(!info.caseSensitive);
  CHECK(info.hashedNames);
  CHECK_EQ(info.files, 6u);
  CHECK_EQ(info.directories, 1u);
  CHECK_EQ(info.symlinks, 2u);
  CHECK_EQ(info.modified, 1798000000000000000u);
  CHECK_EQ(info.uuid[0], 0xa0);

  ApfsVolume volume;
  REQUIRE(volume.open(container, info, error) == OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  CHECK_EQ(found.entries.size(), 10u);
  CHECK_EQ(found.entries.count("\303\251"), 1u);
  CHECK_EQ(found.entries.count("a:b"), 1u);
  const image::VolumeEntry &file = found.entries["folder/large"];
  CHECK_EQ(file.mode, 0104755u);
  CHECK_EQ(file.uid, 501u);
  CHECK_EQ(file.gid, 20u);
  CHECK_EQ(file.mtime, 1000000000);
  CHECK_EQ(file.size, 100000u);
  Bytes content(100000);
  REQUIRE(volume.readFile(file, 0, content.data(), content.size(), error));
  CHECK(content == pattern(100000));
  CHECK(file.linkInode != 0);
  CHECK_EQ(found.entries["large2"].linkInode, file.linkInode);
  CHECK_EQ(found.entries["large2"].fileId, file.fileId);
  CHECK_EQ(found.entries["folder"].mode, 041700u);
  CHECK_EQ(found.entries["folder/small"].linkInode, 0u);
  CHECK_EQ(found.entries["folder/empty"].size, 0u);
  CHECK_EQ(found.entries["link"].mode, 0120755u);
  std::string target;
  REQUIRE(volume.readLink(found.entries["link"], target, error));
  CHECK_EQ(target, "folder/small");
  REQUIRE(volume.readLink(found.entries["long"], target, error));
  CHECK_EQ(target, std::string(1023, 't'));
}

// As on volumes that macOS 27 made: by the bytes of the name, although its
// length is stored before it.
TEST("the attributes of a file are in the order of their names") {
  Input tree("Attributes");
  const size_t file = tree.addFile(0, "f", pattern(1));
  const std::vector<std::string> names = {
      "com.apple.fs.z", "com.apple.quarantine", "org.osxcross.large",
      "org.osxcross.over", "z"};

  for (size_t i = names.size(); i > 0; --i)
    tree.addAttribute(file, names[i - 1], pattern(1));

  const Built built = build(tree, settings());
  const std::vector<Leaf> records = readRecords(built);
  std::vector<std::string> found;

  for (const Leaf &record :
       find(records, lookUp(records, 2, "f"), RECORD_XATTR))
    found.push_back(std::string(record.key.begin() + 10, record.key.end() - 1));

  CHECK_EQ(found, names);
}

TEST("the records of files and attributes of an APFS volume") {
  Input tree("Attributes");
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 0755);
  const size_t first = tree.addFile(0, "first", pattern(5000), 0640);
  tree.addLink(folder, "second", first);
  tree.addAttribute(first, "user.big", pattern(3801));
  tree.addAttribute(first, "user.most", pattern(3800));
  tree.addAttribute(first, "user.empty", Bytes());
  tree.entries[first].finderInfo = pattern(32);
  tree.entries[first].resourceFork = source(pattern(10));
  tree.addAttribute(folder, "com.apple.quarantine", pattern(3));
  const size_t plain = tree.addFile(0, "plain", Bytes());
  tree.entries[plain].resourceFork = source(Bytes());
  tree.addSymlink(0, "link", "first");

  const Built built = build(tree, settings());
  const Image image(built.volume, built.metadataBlocks, built.dataBlocks);
  const std::vector<Leaf> records = readRecords(built);
  CHECK_EQ(lookUp(records, 1, "root"), 2u);
  CHECK_EQ(lookUp(records, 1, "private-dir"), 3u);
  const uint64_t id = lookUp(records, 2, "first");
  const uint64_t folderId = lookUp(records, 2, "folder");
  CHECK_EQ(lookUp(records, folderId, "second"), id);

  const Leaf inode = find(records, id, RECORD_INODE).at(0);
  InodeRecord parsed;
  std::string error;
  REQUIRE(parseInode(inode.key.data(), inode.key.size(), inode.value.data(),
                     inode.value.size(), parsed, error));
  CHECK_EQ(parsed.parent, 2u);
  CHECK_EQ(parsed.stream, id);
  CHECK_EQ(parsed.modified, 1000000000123456789);
  CHECK_EQ(util::readLE64(&inode.value[16]), 1000000000123456789u); // birth
  CHECK_EQ(util::readLE64(&inode.value[32]), 1798000000000000000u); // change
  CHECK_EQ(parsed.links, 2);
  CHECK_EQ(parsed.mode, 0100640u);
  // Finder information and a resource fork.
  CHECK_EQ(parsed.flags, 0x4100u);
  CHECK(parsed.hasStream);
  CHECK_EQ(parsed.streamSize, 5000u);

  const Leaf folderInode = find(records, folderId, RECORD_INODE).at(0);
  CHECK_EQ(util::readLE32(&folderInode.value[56]), 1u);
  CHECK_EQ(util::readLE64(&folderInode.value[48]), 0x8000u);
  const Leaf root = find(records, 2, RECORD_INODE).at(0);
  CHECK_EQ(util::readLE32(&root.value[56]), 4u);
  // An empty resource fork is none.
  const uint64_t plainId = lookUp(records, 2, "plain");
  CHECK_EQ(util::readLE64(&find(records, plainId, RECORD_INODE)[0].value[48]),
           0x8000u);
  CHECK(find(records, plainId, RECORD_DSTREAM_ID).empty());
  CHECK(find(records, plainId, RECORD_XATTR).empty());

  std::map<std::string, Attribute> attributes = attributesOf(records, id);
  CHECK_EQ(attributes.size(), 5u);
  CHECK_EQ(attributes["user.most"].flags, 2);
  CHECK(attributes["user.most"].data == pattern(3800));
  CHECK_EQ(attributes["user.empty"].flags, 2);
  CHECK(attributes["user.empty"].data.empty());
  CHECK_EQ(attributes["com.apple.FinderInfo"].flags, 2);
  CHECK(attributes["com.apple.FinderInfo"].data == pattern(32));
  CHECK_EQ(attributes["user.big"].flags, 0x11);
  CHECK(readStream(image, records, attributes["user.big"]) == pattern(3801));
  CHECK_EQ(util::readLE64(&attributes["user.big"].data[32]), 0u); // written
  const Attribute &fork = attributes["com.apple.ResourceFork"];
  CHECK_EQ(fork.flags, 1);
  CHECK(readStream(image, records, fork) == pattern(10));
  CHECK_EQ(util::readLE64(&fork.data[32]), 10u);
  CHECK(attributesOf(records, folderId)["com.apple.quarantine"].data ==
        pattern(3));

  const uint64_t link = lookUp(records, 2, "link");
  Attribute target = attributesOf(records, link)["com.apple.fs.symlink"];
  CHECK_EQ(target.flags, 6);
  CHECK_EQ(std::string(target.data.begin(), target.data.end()),
           std::string("first\0", 6));

  const std::vector<Leaf> siblings = find(records, id, RECORD_SIBLING_LINK);
  REQUIRE(siblings.size() == 2);
  CHECK_EQ(util::readLE64(siblings[0].value.data()), 2u);
  CHECK_EQ(util::readLE64(siblings[1].value.data()), folderId);

  for (const Leaf &sibling : siblings) {
    const uint64_t number = util::readLE64(&sibling.key[8]);
    const std::vector<Leaf> map = find(records, number, RECORD_SIBLING_MAP);
    REQUIRE(map.size() == 1);
    CHECK_EQ(util::readLE64(map[0].value.data()), id);
  }
}

TEST("names that APFS takes for the same one") {
  Input tree("Names");
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 0755);
  tree.addFile(folder, "Name", pattern(1));
  tree.addFile(folder, "name", pattern(2));
  tree.addFile(0, "name", pattern(3));
  CHECK_CONTAINS(refusal(tree), "folder/Name and folder/name");

  const Built built = build(tree, settings(true));
  const Image image(built.volume, built.metadataBlocks, built.dataBlocks);
  Container container;
  std::string error;
  REQUIRE(container.open(image, error) == OPENED);
  CHECK(container.volumes()[0].caseSensitive);
  ApfsVolume volume;
  REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  CHECK_EQ(found.entries.size(), 4u);

  Input composed("Forms");
  composed.addFile(0, "\303\251", pattern(1));
  composed.addFile(0, "e\314\201", pattern(1));
  CHECK_CONTAINS(refusal(composed, settings(true)), "the same");
}

TEST("what an APFS volume cannot store") {
  Input longTarget("Links");
  const size_t folder = longTarget.add(0, "d", image::VOLUME_FOLDER, 0755);
  longTarget.addSymlink(folder, "l", std::string(1024, 't'));
  CHECK_EQ(refusal(longTarget),
           "d/l: the target of the symbolic link is longer than 1023 bytes");

  Input unassigned("Names");
  unassigned.addFile(0, "\355\236\244", pattern(1));
  CHECK_CONTAINS(refusal(unassigned), "U+D7A4");

  Input attribute("Attributes");
  const size_t file = attribute.addFile(0, "f", pattern(1));
  attribute.addAttribute(file, std::string(128, 'a'), pattern(1));
  CHECK_CONTAINS(refusal(attribute), "longer than 127 bytes");

  Input volumeName(std::string(256, 'v'));
  CHECK_CONTAINS(refusal(volumeName), "the name of the volume");

  Input size("Size");
  size.addFile(0, "f", pattern(1));
  VolumeSettings little = settings();
  little.metadataLimit = 1000;
  CHECK_CONTAINS(refusal(size, little), "bytes of memory");

  Input many("Many");

  for (int i = 0; i < 100; ++i) {
    const size_t index = many.addFile(0, std::to_string(i), Bytes());
    many.addAttribute(index, "user.a", pattern(3800));
  }

  little.metadataLimit = 200000;
  CHECK_CONTAINS(refusal(many, little), "bytes of memory");

  // Of 380000 bytes of values the caller has a copy, too, and the records and
  // the nodes are two more.
  little.metadataLimit = 1500000;
  CHECK_CONTAINS(refusal(many, little), "bytes of memory");
  little.metadataLimit = 2000000;
  VolumeWriter writer;
  std::string error;
  CHECK(writer.prepare(many.entries, little, error));
}

TEST("an empty APFS volume and one with many files") {
  Input empty("");
  const Built none = build(empty, settings());
  CHECK_EQ(none.volume.nextObjectId, 1030u);
  CHECK_EQ(none.dataBlocks, 0u);
  {
    const Image image(none.volume, none.metadataBlocks, 0);
    Container container;
    std::string error;
    REQUIRE(container.open(image, error) == OPENED);
    CHECK_EQ(container.volumes()[0].name, "untitled");
    ApfsVolume volume;
    REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
    Collect found;
    REQUIRE(volume.walk(found, error));
    CHECK(found.entries.empty());
  }

  Input tree("Many");

  for (int i = 0; i < 6000; ++i)
    tree.addFile(0, "file" + std::to_string(i), Bytes(i % 3, 'x'));

  const Built built = build(tree, settings());
  uint32_t levels = 0;
  const std::vector<Leaf> records = readRecords(built, &levels);
  CHECK_EQ(levels, 3u);
  CHECK(built.volume.nextObjectId > 1030 + 200);
  const Image image(built.volume, built.metadataBlocks, built.dataBlocks);
  Container container;
  std::string error;
  REQUIRE(container.open(image, error) == OPENED);
  ApfsVolume volume;
  REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
  Collect found;
  REQUIRE(volume.walk(found, error));
  CHECK_EQ(found.entries.size(), 6000u);

  // The same input gives the same blocks.
  const Built again = build(tree, settings());
  REQUIRE(again.volume.blocks.size() == built.volume.blocks.size());

  for (size_t i = 0; i < built.volume.blocks.size(); ++i)
    CHECK(again.volume.blocks[i].data == built.volume.blocks[i].data);
}

// Two names with the same hash and different lengths are ordered by the field
// of hash and length, also when they are in two leaves.
TEST("APFS directory entries with equal hashes") {
  CHECK_EQ(getNameHash("a6307", false), getNameHash("a3422xxxxxx", false));
  const uint32_t hash = getNameHash("a6307", false);
  std::vector<std::string> fillers;

  for (int i = 0; fillers.size() < 200; ++i) {
    const std::string name = "f" + std::to_string(i);

    if (getNameHash(name, false) < hash)
      fillers.push_back(name);
  }

  bool split = false;

  for (size_t count = 0; count < fillers.size() && !split; ++count) {
    Input tree("Ties");
    tree.addFile(0, "a3422xxxxxx", pattern(1));
    tree.addFile(0, "a6307", pattern(1));

    for (size_t i = 0; i < count; ++i)
      tree.addFile(0, fillers[i], Bytes());

    const Built built = build(tree, settings());

    // Whether a leaf ends with the first of the two names.
    for (const Block &block : built.volume.blocks) {
      const ObjectHeader header = parseObjectHeader(block.data.data());

      if (header.subtype != OBJECT_FS_TREE ||
          util::readLE16(&block.data[34]) != 0)
        continue;

      Node node;
      NodeLayout layout;
      layout.format = KEY_RECORD_HASHED;
      std::string error;
      REQUIRE(node.parse(Bytes(block.data), layout,
                         header.id == FsTreeRootId &&
                             (util::readLE16(&block.data[32]) & 1) != 0,
                         error));
      uint32_t size;
      const uint8_t *key = node.keyData(node.count() - 1, size);
      split = split || (size == 24 && std::string(key + 12, key + 23) ==
                                          "a3422xxxxxx");
    }

    if (!split)
      continue;

    const std::vector<Leaf> records = readRecords(built);
    std::vector<std::string> names;

    for (const Leaf &record : find(records, 2, RECORD_DIR_ENTRY)) {
      if (nameOf(record)[0] == 'a')
        names.push_back(nameOf(record));
    }

    CHECK(names == std::vector<std::string>({"a3422xxxxxx", "a6307"}));
  }

  CHECK(split);
}

// Pairs of names with one hash, in the order in which macOS 27 keeps them in a
// volume of its own. The shorter name is not the first one.
TEST("APFS directory entries with equal hashes are ordered by their bytes") {
  const std::vector<std::string> ignoringCase = {
      "X0z\xc3\xa9"
      "9t\xc3\x89Y",
      "\xc3\x89gat-",
      "f9c-ttc9",
      "\xc3\x89"
      "a_Bbf",
      "X0f\xc3\xb6Y9t0",
      "\xc3\x9fZZX\xc3\x9f",
      "\xc3\x9f"
      "b\xc3\x89"
      "B__",
      "\xc3\xa9--z--"};
  const std::vector<std::string> withCase = {
      "Zz\xc3\xb6X\xc3\x89_b-",
      "Z\xc3\xa4Zf9",
      "g\xc3\x89"
      "cY\xc3\x89Ytc",
      "\xc3\xa4\xc3\x89"
      "ctag",
      "\xc3\x9fgYXX\xc3\xa9"
      "9\xc3\xb6",
      "\xc3\xa9Y9B--zt",
      "\xc3\x9f-f\xc3\x9f"
      "f_\xc3\xb6"
      "9",
      "\xc3\xa4\xc3\xb6X0c\xc3\x9f"};

  for (const bool caseSensitive : {false, true}) {
    const std::vector<std::string> &expected =
        caseSensitive ? withCase : ignoringCase;
    Input tree("Order");

    for (size_t i = expected.size(); i > 0; --i)
      tree.addFile(0, expected[i - 1], Bytes());

    const Built built = build(tree, settings(caseSensitive));
    std::vector<std::string> names;

    for (const Leaf &record :
         find(readRecords(built), 2, RECORD_DIR_ENTRY))
      names.push_back(nameOf(record));

    CHECK(names == expected);
  }
}
