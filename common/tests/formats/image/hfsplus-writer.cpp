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

// The volumes of the writer are read by HfsVolume and checked and listed by
// scripts/hfs-check.py, which shares nothing with the writer.

#include "common/formats/image/hfsplus-writer.h"

#include <algorithm>
#include <map>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/image/hfsplus.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Deterministic bytes that differ from each other at every position.
Bytes pattern(size_t size) {
  Bytes bytes(size);

  for (size_t i = 0; i < size; ++i)
    bytes[i] = static_cast<uint8_t>(i * 31 + i / 251);

  return bytes;
}

// A size without data, for volumes that are refused before they are read.
class HugeSource : public archive::Source {
public:
  uint64_t size() const override { return INT64_MAX; }

  bool read(uint64_t, uint8_t *, size_t, std::string &error) const override {
    error = "read of a source without data";
    return false;
  }
};

class OwnedSource : public archive::Source {
public:
  explicit OwnedSource(const Bytes &bytes) : bytes(bytes) {}

  uint64_t size() const override { return bytes.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    std::copy(bytes.begin() + offset, bytes.begin() + offset + count, buffer);
    return true;
  }

private:
  Bytes bytes;
};

std::shared_ptr<const archive::Source> source(const Bytes &bytes) {
  return std::make_shared<OwnedSource>(bytes);
}

// A tree of entries, built with indexes of the folders.
struct Tree {
  explicit Tree(const std::string &volumeName) {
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
    entries.push_back(entry);
    return entries.size() - 1;
  }

  size_t addFile(size_t parent, const std::string &name, const Bytes &content,
                 unsigned mode = 0644) {
    const size_t index = add(parent, name, image::VOLUME_FILE, mode);
    entries[index].data = source(content);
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

image::HfsVolumeOptions options() {
  image::HfsVolumeOptions result;
  result.time = 1798000000;

  for (int i = 0; i < 8; ++i)
    result.volumeId[i] = static_cast<uint8_t>(0xa0 + i);

  return result;
}

Bytes read(const image::HfsPlusWriter &writer) {
  Bytes volume(static_cast<size_t>(writer.size()));
  std::string error;
  // In pieces that do not fit the blocks.
  for (size_t at = 0; at < volume.size(); at += 3000)
    REQUIRE(writer.read(at, &volume[at],
                        std::min<size_t>(3000, volume.size() - at), error));
  return volume;
}

// The listing of scripts/hfs-check.py, which fails for a damaged volume.
std::string check(const Bytes &volume) {
  const std::string path = ut::tmpDir() + "/volume.hfs";
  REQUIRE(platform::writeFile(path, volume));
  return harness::runPython(
             std::string("import runpy, sys\n"
                         "sys.argv = ['hfs-check', sys.argv[1]]\n"
                         "runpy.run_path(r'") +
                 UT_COMMON_DIR "/tests/scripts/hfs-check.py"
                               "', run_name='__main__')\n",
             {path})
      .out;
}

std::string build(const Tree &tree, Bytes &volume,
                  const image::HfsVolumeOptions &volumeOptions = options()) {
  image::HfsPlusWriter writer;
  std::string error;
  REQUIRE(writer.build(tree.entries, volumeOptions, error));
  volume = read(writer);
  return check(volume);
}

std::string refusal(const Tree &tree,
                    const image::HfsVolumeOptions &volumeOptions = options()) {
  image::HfsPlusWriter writer;
  std::string error;
  CHECK(!writer.build(tree.entries, volumeOptions, error));
  return error;
}

// The entries that HfsVolume passes, by path.
class Collect : public image::VolumeVisitor {
public:
  Action entry(const image::VolumeEntry &entry) override {
    entries[entry.path] = entry;
    return CONTINUE;
  }

  std::map<std::string, image::VolumeEntry> entries;
};

std::string hex(const Bytes &bytes) {
  static const char Digits[] = "0123456789abcdef";
  std::string text;

  for (uint8_t byte : bytes) {
    text += Digits[byte >> 4];
    text += Digits[byte & 15];
  }

  return text;
}

// The writer of the listing shows the first 16 digits of the SHA-256.
std::string summary(const Bytes &bytes) {
  if (bytes.size() <= 32)
    return hex(bytes);

  const std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA256);
  hasher->update(bytes.data(), bytes.size());
  Bytes digest(32);
  hasher->finish(digest.data());
  return "sha256:" + hex(digest).substr(0, 16);
}

} // unnamed namespace

TEST("an empty HFS+ volume") {
  Tree tree("Empty");
  Bytes volume;
  const std::string listing = build(tree, volume);
  CHECK_CONTAINS(listing, "volume Empty block=4096 blocks=");
  CHECK_CONTAINS(listing, "files=0 folders=0");
  CHECK_CONTAINS(listing,
                 "D . mode=40755 uid=501 gid=20 mtime=1000000000\n");
  CHECK_EQ(volume.size() % 4096, 0u);
}

TEST("HfsVolume reads the files, folders and links of a written volume") {
  Tree tree("Read back");
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 0700);
  tree.addFile(folder, "small", pattern(10));
  tree.addFile(folder, "large", pattern(100000), 04755);
  tree.addFile(folder, "empty", Bytes(), 0600);
  const size_t link = tree.add(0, "link", image::VOLUME_SYMLINK, 0777);
  tree.entries[link].target = "folder/small";
  tree.addFile(0, "a:b", pattern(1));
  tree.addFile(0, "\303\251", pattern(2));
  // U+2400 is stored as the NUL of the HFS+ private folder names.
  tree.addFile(0, "n\342\220\200n", pattern(3));

  Bytes volume;
  build(tree, volume);
  archive::MemorySource source(volume);
  image::HfsVolume reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  CHECK_EQ(reader.volumeName(), "Read back");
  Collect found;
  REQUIRE(reader.walk(found, error));
  CHECK_EQ(found.entries.size(), 8u);
  CHECK_EQ(found.entries.count("a:b"), 1u);
  CHECK_EQ(found.entries.count("n\342\220\200n"), 1u);
  // Decomposed.
  CHECK_EQ(found.entries.count("e\314\201"), 1u);

  const image::VolumeEntry &large = found.entries["folder/large"];
  CHECK_EQ(large.mode, 0104755u);
  CHECK_EQ(large.uid, 501u);
  CHECK_EQ(large.gid, 20u);
  CHECK_EQ(large.mtime, 1000000000);
  CHECK_EQ(large.size, 100000u);
  CHECK_EQ(large.linkInode, 0u);
  Bytes content(100000);
  REQUIRE(reader.readFile(large, 0, content.data(), content.size(), error));
  CHECK(content == pattern(100000));
  CHECK_EQ(found.entries["folder/empty"].size, 0u);
  CHECK_EQ(found.entries["folder"].mode, 040700u);

  const image::VolumeEntry &symlink = found.entries["link"];
  CHECK_EQ(symlink.mode, 0120755u);
  std::string target;
  REQUIRE(reader.readLink(symlink, target, error));
  CHECK_EQ(target, "folder/small");
}

TEST("hard links share an inode in the private folder") {
  Tree tree("Links");
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 0755);
  const size_t first = tree.addFile(0, "first", pattern(5000), 0640);
  tree.addLink(folder, "second", first);
  tree.addLink(0, "third", first);
  tree.addFile(0, "other", pattern(3));
  tree.addAttribute(first, "user", pattern(4));

  Bytes volume;
  const std::string listing = build(tree, volume);
  const std::string data = summary(pattern(5000));
  CHECK_CONTAINS(listing, "F first mode=100640 uid=501 gid=20 "
                          "mtime=1000000000 size=5000 data=" +
                              data + " links=3 inode=");
  CHECK_CONTAINS(listing, "F folder/second ");
  CHECK_CONTAINS(listing, "F third ");
  CHECK_CONTAINS(listing, "A first user 4 " + summary(pattern(4)));
  CHECK_CONTAINS(listing, "files=5 folders=3");

  // HfsVolume does not list the private folders.
  archive::MemorySource source(volume);
  image::HfsVolume reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  Collect found;
  REQUIRE(reader.walk(found, error));
  CHECK_EQ(found.entries.size(), 5u);
  CHECK(found.entries["first"].linkInode != 0);
  CHECK_EQ(found.entries["first"].linkInode,
           found.entries["folder/second"].linkInode);
  CHECK_EQ(found.entries["third"].size, 5000u);
}

TEST("inline and fork attributes and resource forks") {
  Tree tree("Attributes");
  const size_t file = tree.addFile(0, "file", pattern(100));
  tree.addAttribute(file, "empty", Bytes());
  tree.addAttribute(file, "inline", pattern(3802));
  tree.addAttribute(file, "forked", pattern(3803));
  tree.addAttribute(file, "\303\251t\303\251", pattern(2));
  tree.addAttribute(0, "root", pattern(1));
  const size_t folder = tree.add(0, "folder", image::VOLUME_FOLDER, 0755);
  tree.addAttribute(folder, "folder", pattern(1));
  const size_t link = tree.add(0, "link", image::VOLUME_SYMLINK, 0777);
  tree.entries[link].target = "file";
  tree.addAttribute(link, "link", pattern(1));
  const size_t resource = tree.addFile(0, "resource", Bytes());
  tree.entries[resource].resourceFork = source(pattern(9000));
  tree.entries[resource].finderInfo.assign(32, 0);
  tree.entries[resource].finderInfo[0] = 'T';

  Bytes volume;
  const std::string listing = build(tree, volume);
  CHECK_CONTAINS(listing, "A file empty 0  inline\n");
  CHECK_CONTAINS(listing,
                 "A file inline 3802 " + summary(pattern(3802)) + " inline\n");
  CHECK_CONTAINS(listing,
                 "A file forked 3803 " + summary(pattern(3803)) + " fork\n");
  CHECK_CONTAINS(listing, "A file \303\251t\303\251 2 ");
  CHECK_CONTAINS(listing, "A . root 1 ");
  CHECK_CONTAINS(listing, "A folder folder 1 ");
  CHECK_CONTAINS(listing, "A link link 1 ");
  CHECK_CONTAINS(listing, "F resource mode=100644 uid=501 gid=20 "
                          "mtime=1000000000 finder=54");
  CHECK_CONTAINS(listing, "size=0 data= rsrc=9000:" + summary(pattern(9000)));
}

// More files than one node of the catalog holds, so that the tree has index
// nodes, and enough blocks for a second block of the allocation file.
TEST("many files and a large volume") {
  Tree tree("Many");

  for (int i = 0; i < 2000; ++i)
    tree.addFile(0, "file" + std::to_string(i), pattern(i % 3));

  tree.addFile(0, "big", pattern(150 << 20));
  Bytes volume;
  const std::string listing = build(tree, volume);
  CHECK_CONTAINS(listing, "files=2001 folders=0");
  CHECK_CONTAINS(listing, "F big ");
  CHECK_CONTAINS(listing, "size=157286400 data=" + summary(pattern(150 << 20)));
}

TEST("a volume of a given size has the alternate header at its end") {
  Tree tree("Sized");
  tree.addFile(0, "file", pattern(100));
  image::HfsVolumeOptions sized = options();

  // 8 sectors of the last block, and 1 or 7 sectors behind it.
  for (uint64_t sectors : {4096ull, 4097ull, 4103ull, 4104ull}) {
    ut::Context context(std::to_string(sectors));
    sized.sectors = sectors;
    Bytes volume;
    const std::string listing = build(tree, volume, sized);
    CHECK_EQ(volume.size(), sectors * 512);
    CHECK_CONTAINS(listing, "blocks=" + std::to_string(sectors / 8) + " ");
  }

  sized.sectors = 200;
  CHECK_EQ(refusal(tree, sized), "No space left on device");
}

TEST("the writer refuses what cannot be a volume") {
  {
    Tree tree("T");
    tree.addFile(0, "a", Bytes());
    tree.addFile(0, "A", Bytes());
    CHECK_EQ(refusal(tree), "a and A have the same name for HFS+");
  }
  {
    Tree tree("T");
    tree.addFile(0, "\303\251", Bytes());
    tree.addFile(0, "e\314\201", Bytes());
    CHECK_CONTAINS(refusal(tree), "have the same name for HFS+");
  }
  {
    Tree tree("T");
    tree.add(0, ".HFS+ Private Directory Data\r", image::VOLUME_FOLDER, 0755);
    CHECK_CONTAINS(refusal(tree), "the name is reserved for hard links");
  }
  {
    Tree tree("T");
    tree.addFile(0, "\342\200\214", Bytes());
    CHECK_CONTAINS(refusal(tree), "characters that HFS+ ignores");
  }
  {
    Tree tree("T");
    const size_t file = tree.addFile(0, "f", Bytes());
    tree.entries[file].finderInfo.assign(31, 0);
    CHECK_EQ(refusal(tree), "f: the Finder info does not have 32 bytes");
    tree.entries[file].finderInfo.assign(32, 0);
    const std::string link = "hlnkhfs+";
    std::copy(link.begin(), link.end(), tree.entries[file].finderInfo.begin());
    CHECK_EQ(refusal(tree),
             "f: the Finder info has the type and creator of a link");
  }
  {
    Tree tree("T");
    const size_t file = tree.addFile(0, "f", Bytes());
    tree.addAttribute(file, std::string(128, 'n'), Bytes(1));
    CHECK_CONTAINS(refusal(tree), "longer than 127 UTF-16 units");
  }
  {
    Tree tree("T");
    const size_t file = tree.addFile(0, "f", Bytes());
    const image::VolumeInputAttribute attribute = {"user.a", nullptr};
    tree.entries[file].attributes.push_back(attribute);
    CHECK_EQ(refusal(tree), "f: the attribute user.a has no value");
  }
  {
    Tree tree("T");
    tree.addFile(0, "f", Bytes());
    image::HfsVolumeOptions limited = options();
    limited.metadataLimit = 100;
    CHECK_EQ(refusal(tree, limited),
             "the names and attributes need more than 100 bytes of memory");
  }
}

// The blocks of these files add up to 2^64.
TEST("the writer refuses files whose sizes overflow the sum of the blocks") {
  Tree tree("T");
  const std::shared_ptr<const archive::Source> huge =
      std::make_shared<HugeSource>();

  for (int i = 0; i < 8192; ++i)
    tree.entries[tree.addFile(0, std::to_string(i), Bytes())].data = huge;

  CHECK_EQ(refusal(tree), "the volume is too large");
}

// HfsVolume reads this date as the Unix time 0, and 2040 is the last year of
// an HFS+ date.
TEST("dates outside of HFS+ are clamped") {
  Tree tree("Dates");
  const size_t old = tree.addFile(0, "old", Bytes());
  tree.entries[old].modificationTime = INT64_MIN;
  const size_t late = tree.addFile(0, "late", Bytes());
  tree.entries[late].modificationTime = INT64_MAX;
  const size_t epoch = tree.addFile(0, "epoch", Bytes());
  tree.entries[epoch].modificationTime = -2082844800;
  Bytes volume;
  const std::string listing = build(tree, volume);
  CHECK_CONTAINS(listing, "F old mode=100644 uid=501 gid=20 "
                          "mtime=-2082844799 ");
  CHECK_CONTAINS(listing, "F epoch mode=100644 uid=501 gid=20 "
                          "mtime=-2082844799 ");
  CHECK_CONTAINS(listing, "F late mode=100644 uid=501 gid=20 "
                          "mtime=2212122495 ");
}

TEST("HFS+ has only the creation date of the volume in local time") {
  image::HfsVolumeOptions local = options();
  local.utcOffset = -3600;
  Bytes volume;
  build(Tree("vol"), volume, local);
  const uint32_t utc = static_cast<uint32_t>(local.time + 2082844800);
  CHECK_EQ(util::readBE32(&volume[1024 + 16]), utc - 3600);
  CHECK_EQ(util::readBE32(&volume[1024 + 20]), utc);
  CHECK_EQ(util::readBE32(&volume[1024 + 28]), utc);
}

TEST("HFS+ drops the nanoseconds of times") {
  Tree tree("Times");
  tree.addFile(0, "file", pattern(10));
  image::HfsPlusWriter whole;
  std::string error;
  REQUIRE(whole.build(tree.entries, options(), error));
  tree.entries[1].modificationNanoseconds = 999999999;
  image::HfsPlusWriter fraction;
  REQUIRE(fraction.build(tree.entries, options(), error));
  CHECK(read(whole) == read(fraction));
}
