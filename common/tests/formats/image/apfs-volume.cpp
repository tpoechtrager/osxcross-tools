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

// The files of the APFS containers that scripts/fixtures/apfs.py writes from
// a description, and what is wrong with the damaged ones.

#include "common/formats/image/apfs/volume.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/apfs-image.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/volume-lister.h"
#include "test-framework/test.h"

namespace {

using namespace image::apfs;
using image::VolumeEntry;

typedef std::vector<uint8_t> Bytes;

// Where a reader notices that a container cannot be read.
enum Stage { CONTAINER, OPEN, WALK, READ };

struct Problem {
  const char *name;
  Stage stage;
  const char *message; // a part of it
};

const Problem Problems[] = {
    {"encrypted", OPEN, "the volume is encrypted"},
    {"fusion", CONTAINER, "Fusion drives are not supported"},
    {"nx-version1", CONTAINER,
     "the prerelease version 1 of APFS is not supported"},
    {"nx-unknown-incompat", CONTAINER,
     "the container has unknown incompatible features"},
    {"noncontiguous-descriptors", CONTAINER,
     "a checkpoint area in several parts is not supported"},
    {"incomplete-restore", OPEN, "the volume was not restored completely"},
    {"reserved-40", OPEN,
     "the volume has unknown incompatible features (0x40)"},
    {"unknown-incompat", OPEN,
     "the volume has unknown incompatible features (0x10000)"},
    {"revert-to-xid", OPEN, "the volume is to be reverted to a snapshot"},
    {"root-to-xid", OPEN, "the volume uses the files of a snapshot"},
    {"sealed-sha512-256", OPEN,
     "the volume is sealed with SHA-512/256, which is not supported"},
    {"sealed-unknown-hash", OPEN,
     "the volume is sealed with an unknown hash algorithm"},
    {"gpt-4096", CONTAINER, "there is no APFS container"},
    {"dir-two-parents", WALK, "'f00': the directory is not a child"},
    {"dir-cycle-self", WALK, "'dir/sub/c': the directory is not a child"},
    {"dir-cycle-ancestor", WALK, "'dir/sub/c': the directory is not a child"},
    {"dir-cycle-root", WALK,
     "'dir/sub/c': the number of its inode is reserved"},
    {"dir-two-names", WALK, "'dir': a directory with two names"},
    {"too-deep", WALK, "nested too deeply"},
    {"name-slash", WALK,
     "'dir': an empty name, '.', '..' or a name with a '/'"},
    {"name-slash-up", WALK,
     "'dir': an empty name, '.', '..' or a name with a '/'"},
    {"name-dot", WALK, "'dir': an empty name, '.', '..' or a name with a '/'"},
    {"name-dotdot", WALK,
     "'dir': an empty name, '.', '..' or a name with a '/'"},
    {"name-empty", WALK,
     "'dir': an empty name, '.', '..' or a name with a '/'"},
    {"name-no-nul", WALK,
     "'dir': a name without a NUL at its end, or with another one"},
    {"name-embedded-nul", WALK,
     "'dir': a name without a NUL at its end, or with another one"},
    {"name-twice", WALK, "'dir': two entries with the name 'a'"},
    {"name-length-too-long", WALK, "'dir': wrong length of a name"},
    {"name-length-too-short", WALK, "'dir': wrong length of a name"},
    {"missing-inode", WALK, "'dir/a': its inode is missing"},
    {"child-reserved", WALK, "'dir/a': the number of its inode is reserved"},
    {"child-zero", WALK, "'dir/a': the number of its inode is reserved"},
    {"type-mismatch-dir", WALK, "'dir/a': its type is not that of its inode"},
    {"type-mismatch-symlink", WALK,
     "'dir/a': its type is not that of its inode"},
    {"mode-without-type", WALK, "'dir/b': its type is not that of its inode"},
    {"xfield-dstream-short", WALK,
     "'dir/b': its inode has damaged extended fields"},
    {"dstream-size-too-large", WALK, "its extents end too early"},
    {"uncompressed-size-wrong", WALK,
     "'attr-packed': the size of a compressed file"},
    {"inode-value-short", WALK, "'dir/b': its inode has the wrong size"},
    {"xfield-count-too-large", WALK,
     "'dir/b': its inode has damaged extended fields"},
    {"xfield-size-outside", WALK,
     "'dir/b': its inode has damaged extended fields"},
    {"drec-value-short", WALK, "'dir': a directory entry has the wrong size"},
    {"extent-outside", WALK, "an extent is outside of the container"},
    {"extent-past-end", WALK, "an extent is outside of the container"},
    {"extent-block-overflow", WALK, "an extent is outside of the container"},
    {"extent-unaligned-length", WALK, "invalid length of an extent"},
    {"extent-zero-length", WALK, "the keys of a node are not in order"},
    {"extent-overlap", WALK, "its extents have a gap or overlap"},
    {"extent-gap", WALK, "its extents have a gap or overlap"},
    {"extent-not-at-zero", WALK, "its extents have a gap or overlap"},
    {"extent-sum-short", WALK, "its extents end too early"},
    {"extent-length-overflow", WALK, "an extent is outside of the container"},
    {"rsrc-stream-huge", WALK, "its extents end too early"},
    {"symlink-stream-huge", WALK,
     "'sym': an attribute with a data stream is too large"},
    {"decmpfs-stream-huge", WALK,
     "'attr-packed': an attribute with a data stream is too large"},
    {"xattr-length-outside", WALK, "'sym': an attribute has the wrong size"},
    {"decmpfs-bad-magic", READ,
     "attr-packed: a compressed file without its decmpfs attribute"},
    {"decmpfs-short", READ,
     "attr-packed: a compressed file without its decmpfs attribute"},
    {"decmpfs-corrupt-data", READ,
     "attr-packed: corrupt or cut-off compressed data"},
    {"fork-table-outside", READ,
     "packed: the read is not inside the resource fork"},
    {"fork-table-at-end", READ,
     "packed: the read is not inside the resource fork"},
    {"fork-block-outside", READ,
     "packed: the read is not inside the resource fork"},
    {"fork-block-past-end", READ,
     "packed: the read is not inside the resource fork"},
    {"symlink-without-nul", WALK, "'sym': invalid target of a symbolic link"},
    {"symlink-embedded-nul", WALK, "'sym': invalid target of a symbolic link"},
    {"symlink-empty", WALK, "'sym': invalid target of a symbolic link"},
    {"xattr-no-kind", WALK,
     "'sym': an attribute that is neither a data stream nor embedded, or both"},
    {"xattr-two-kinds", WALK,
     "'sym': an attribute that is neither a data stream nor embedded, or both"},
    {"xattr-short-stream", WALK,
     "'packed': an attribute has a damaged data stream"},
    {"symlink-without-target", WALK, "'sym': a symbolic link without a target"},
    {"decmpfs-missing", READ,
     "attr-packed: a compressed file without its decmpfs attribute"},
    {"xattr-twice", WALK, "'sym': two attributes com.apple.fs.symlink"},
    {"decmpfs-without-fork", READ,
     "packed: the read is not inside the resource fork"},
    {"omap-deleted", OPEN, "is deleted"},
    {"omap-encrypted", OPEN, "is encrypted"},
    {"omap-noheader-on-plain-node", OPEN, "a node without a header and a hash"},
    {"omap-address-outside", OPEN, "is outside of the container"},
    {"omap-bad-size", OPEN, "is outside of the container"},
    {"omap-only-newer", OPEN, "is not in the object map"},
    {"omap-missing", OPEN, "is not in the object map"},
    {"volumes-same-block", CONTAINER, "another object"},
    {"volume-index-mismatch", CONTAINER,
     "it belongs to another place in the list of volumes"},
    {"fs-node-oid", WALK, "another object"},
    {"fs-node-xid-future", WALK, "newer than the container superblock"},
    {"fs-node-type", WALK, "another type of object"},
    {"fs-node-subtype", WALK, "another type of object"},
    {"fs-node-level", WALK, "the flags of a node do not match the tree"},
    {"omap-node-oid", OPEN, "another object"},
    {"omap-node-xid-future", OPEN, "newer than the container superblock"},
    {"omap-node-type", OPEN, "another type of object"},
    {"omap-node-subtype", OPEN, "another type of object"},
    {"omap-node-level", OPEN, "the flags of a node do not match the tree"},
    {"node-nkeys-huge", WALK, "the areas of a node are outside of it"},
    {"node-nkeys-zero-in-index", WALK, "a node without records"},
    {"node-table-space-huge", WALK, "the areas of a node are outside of it"},
    {"node-table-offset-outside", WALK,
     "the areas of a node are outside of it"},
    {"key-offset-outside", WALK, "a record is outside of its node"},
    {"key-length-outside", WALK, "a record is outside of its node"},
    {"value-offset-outside", WALK, "a record is outside of its node"},
    {"value-ghost", WALK, "a record without a value"},
    {"value-length-outside", WALK, "a record is outside of its node"},
    {"key-too-short", WALK, "a record has the wrong size"},
    {"child-is-root", WALK, "another type of object"},
    {"child-missing", WALK, "is not in the object map"},
    {"node-size-bad", OPEN, "wrong size of a node"},
    {"root-without-root-flag", OPEN, "the flags of a node do not match"},
    {"fixed-flag-on-variable", WALK,
     "a node with fixed sizes in a tree without them"},
    {"fs-node-checksum", WALK, "wrong checksum"},
    {"omap-node-checksum", OPEN, "wrong checksum"},
    {"volume-checksum", CONTAINER, "wrong checksum"},
    {"all-superblocks-bad", CONTAINER, "is damaged"},
    {"volume-magic", CONTAINER,
     "damaged volume superblock: it is not a volume superblock"},
    {"volume-root-missing", OPEN, "is not in the object map"},
    {"volume-omap-outside", OPEN, "is not in the container"},
    {"block-size-not-power-of-two", CONTAINER, "there is no APFS container"},
    {"block-size-too-small", CONTAINER, "there is no APFS container"},
    {"block-size-too-large", CONTAINER, "there is no APFS container"},
    {"block-count-huge", CONTAINER,
     "the container is larger than the image or partition"},
    {"descriptor-base-outside", CONTAINER,
     "the checkpoint area is outside of the container"},
    {"descriptor-blocks-huge", CONTAINER,
     "the checkpoint area is outside of the container"},
    {"omap-oid-outside", CONTAINER, "is not in the container"},
    {"volume-oid-unknown", CONTAINER, "is not in the object map"},
    {"truncated", CONTAINER,
     "the container is larger than the image or partition"},
    {"only-block-zero", CONTAINER,
     "the checkpoint area is outside of the container"},
    {"sealed-root-hash", OPEN, "the root does not match its hash"},
    {"sealed-hash-offset-outside", OPEN,
     "damaged integrity object: the root hash is outside of it"},
    {"sealed-leaf-changed", WALK, "a node does not match its hash"},
    {"sealed-leaf-free-space-changed", WALK, "a node does not match its hash"},
    {"sealed-index-changed", WALK, "a node does not match its hash"},
    {"sealed-child-overflow", WALK, "invalid number of a child"},
    {"sealed-child-outside", WALK, "is not in the object map"},
    {"sealed-data-changed", READ,
     "dir/b: the data at offset 0 does not match its hash"},
    {"sealed-compressed-data-changed", READ,
     "packed: the data at offset 0 does not match its hash"},
    {"sealed-hashed-length-huge", WALK, "invalid range of a hash"},
    {"sealed-hash-missing", READ, "dir/b: the data at offset 0 has no hash"},
    {"sealed-hash-missing-start", READ,
     "dir/b: the data at offset 0 has no hash"},
    {"sealed-hash-missing-end", READ,
     "dir/b: the data at offset 4096 has no hash"},
    {"sealed-hash-behind-end", WALK, "a hash behind the end of the data"},
    {"sealed-hash-too-long", WALK, "a hash behind the end of the data"},
    {"sealed-hash-overlap", WALK, "two hashes for the same data"},
    {"sealed-hash-unaligned", WALK, "invalid range of a hash"},
    {"sealed-hash-no-blocks", WALK, "invalid range of a hash"},
    {"sealed-hash-wrong-size", WALK, "wrong size of a hash"},
    {"sealed-hole", READ, "hole: the data at offset 0 has no hash"},
    {"sealed-fork-changed", READ,
     "fork: the data at offset 0 does not match its hash"},
    {"sealed-attribute-changed", WALK,
     "cannot read an attribute: the data at offset 0 does not match"},
    {"fext-outside", WALK, "an extent is outside of the container"},
    {"fext-unaligned", WALK, "invalid length of an extent"},
    {"fext-missing", WALK, "its extents end too early"}};

const harness::Case &findCase(const std::string &name) {
  static const std::vector<harness::Case> Cases = harness::loadCases("apfs");

  for (const harness::Case &entry : Cases) {
    if (entry.name == name)
      return entry;
  }

  REQUIRE(!"no such case");
  return Cases[0];
}

// The first volume of a case that can be opened.
struct Opened {
  explicit Opened(const std::string &name)
      : fixture(findCase(name)), source(fixture.input) {
    std::string error;
    REQUIRE(container.open(source, error) == OPENED);
    REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
  }

  std::map<std::string, VolumeEntry> entries() {
    struct Collect : public image::VolumeVisitor {
      Action entry(const VolumeEntry &e) override {
        found[e.path] = e;
        return CONTINUE;
      }

      std::map<std::string, VolumeEntry> found;
    } collect;

    std::string error;
    REQUIRE(volume.walk(collect, error));
    return collect.found;
  }

  const harness::Case &fixture;
  archive::MemorySource source;
  Container container;
  ApfsVolume volume;
};

// What a walk with the limits says, or "".
std::string walkWithLimits(const std::string &name,
                           const ApfsVolume::Limits &limits) {
  struct Count : public image::VolumeVisitor {
    Action entry(const VolumeEntry &) override { return CONTINUE; }
  } count;

  Opened opened(name);
  opened.volume.setLimits(limits);
  std::string error;
  const bool ok = opened.volume.walk(count, error);
  CHECK_EQ(ok, error.empty());
  return error;
}

// The messages of the files, links and resource forks that cannot be read.
class Reader : public harness::VolumeLister {
public:
  explicit Reader(const image::Volume &volume) : VolumeLister(volume) {}

  Action entry(const VolumeEntry &e) override {
    Bytes fork(static_cast<size_t>(e.rsrcSize));
    std::string error;

    if (!volume.readResourceFork(e, 0, fork.data(), fork.size(), error))
      errors += e.path + ": " + error + "\n";

    return VolumeLister::entry(e);
  }
};

// Two directories "a" and "b" with a file "f" of 4096 bytes in each.
struct TwoDirectories {
  explicit TwoDirectories(const harness::apfs::Record &file = makeFile())
      : image(options(file)), source(image.data) {
    std::string error;
    REQUIRE(container.open(source, error) == OPENED);
    REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
  }

  static harness::apfs::Record makeFile() {
    return harness::apfs::makeInode(18, 16, 0100644, 4096);
  }

  static harness::apfs::Image::Options
  options(const harness::apfs::Record &file) {
    namespace built = harness::apfs;
    built::Image::Options result;
    result.records = {built::makeInode(2, 1, 0040755, 0),
                      built::makeName(2, 1, "a", 16, 4),
                      built::makeName(2, 2, "b", 17, 4),
                      built::makeInode(16, 2, 0040755, 0),
                      built::makeName(16, 1, "f", 18, 8),
                      built::makeInode(17, 2, 0040755, 0),
                      built::makeName(17, 1, "f", 19, 8),
                      file,
                      built::makeExtent(18, 0, 4096, built::DataBlock),
                      built::makeInode(19, 17, 0100644, 4096),
                      built::makeExtent(19, 0, 4096, built::DataBlock + 1)};
    return result;
  }

  harness::apfs::Image image;
  archive::MemorySource source;
  Container container;
  ApfsVolume volume;
};

} // unnamed namespace

TEST("apfs volumes have the files of the fixtures and their content") {
  size_t volumes = 0;

  for (const harness::Case &entry : harness::loadCases("apfs")) {
    if (!entry.ok)
      continue;

    ut::Context context(entry.name);
    archive::MemorySource file(entry.input);
    image::UdifImage udif;
    std::unique_ptr<archive::SliceSource> partition;
    std::string error;

    if (entry.format == "apfs-udif") {
      REQUIRE(udif.open(file, error));
      std::vector<image::Partition> partitions;
      REQUIRE(image::readPartitions(udif, partitions, error));
      REQUIRE(partitions.size() == 1);
      partition.reset(new archive::SliceSource(udif, partitions[0].offset,
                                               partitions[0].size));
    }

    Container container;
    REQUIRE(container.open(partition ? static_cast<archive::Source &>(
                                           *partition)
                                     : file,
                           error) == OPENED);

    for (const VolumeInfo &info : container.volumes()) {
      ut::Context which(info.name);
      ApfsVolume volume;
      REQUIRE(volume.open(container, info, error) == OPENED);
      CHECK_EQ(volume.volumeName(), info.name);
      CHECK_EQ(volume.blockSize(), 4096u);
      const Bytes expected =
          info.index == 0
              ? entry.expected
              : harness::loadFile(std::string(UT_DATA_DIR) + "/apfs/" +
                                  entry.name + ".vol" +
                                  std::to_string(info.index + 1) + ".out");
      harness::VolumeLister lister(volume);
      CHECK(volume.walk(lister, error));
      CHECK_EQ(lister.text, harness::expectedListing(expected));
      volumes++;
    }
  }

  CHECK(volumes >= 29);
}

TEST("apfs volumes that are damaged or not supported say why") {
  std::map<std::string, const Problem *> problems;
  size_t seen = 0;

  for (const Problem &problem : Problems)
    problems[problem.name] = &problem;

  for (const harness::Case &entry : harness::loadCases("apfs")) {
    if (entry.ok)
      continue;

    ut::Context context(entry.name);
    REQUIRE(problems.count(entry.name) == 1);
    const Problem &problem = *problems[entry.name];
    seen++;

    archive::MemorySource source(entry.input);
    Container container;
    std::string error;
    Stage stage = CONTAINER;
    Result result = container.open(source, error);

    if (result == OPENED) {
      ApfsVolume volume;
      stage = OPEN;
      result = volume.open(container, container.volumes()[0], error);

      if (result == OPENED) {
        Reader reader(volume);
        stage = WALK;

        if (volume.walk(reader, error)) {
          stage = READ;
          error = reader.errors;
        }
      }
    }

    CHECK_EQ(static_cast<int>(stage), static_cast<int>(problem.stage));
    CHECK_CONTAINS(error, problem.message);

    // The case with other sectors in its partition table is not a container.
    if (entry.format == "apfs-refused" && entry.name != "gpt-4096")
      CHECK(result == UNSUPPORTED);
    else
      CHECK(result != UNSUPPORTED);
  }

  CHECK_EQ(seen, problems.size());
}

TEST("apfs volumes give the same bytes in pieces of any size") {
  // The pieces cut the blocks, the ranges of the hashes and the 64 KiB blocks
  // of the compressed files in other places.
  for (const char *name : {"plain", "sealed"}) {
    Opened opened(name);

    for (size_t piece : {size_t(1000), size_t(16384), size_t(20000),
                         size_t(65537)}) {
      ut::Context context(name + (" " + std::to_string(piece)));
      harness::VolumeLister lister(opened.volume, piece);
      std::string error;
      REQUIRE(opened.volume.walk(lister, error));
      CHECK_EQ(lister.text, harness::expectedListing(opened.fixture.expected));
    }
  }
}

TEST("apfs volumes check the data of sealed volumes unless told not to") {
  struct Row {
    const char *name;
    const char *file;
  };

  for (const Row &row : {Row{"sealed-data-changed", "dir/b"},
                         Row{"sealed-compressed-data-changed", "packed"},
                         Row{"sealed-hash-missing", "dir/b"},
                         Row{"sealed-hash-overlap", "dir/b"},
                         Row{"sealed-hole", "hole"},
                         Row{"sealed-attribute-changed", "stream"}}) {
    ut::Context context(row.name);
    Opened opened(row.name);
    opened.volume.setVerifyData(false);
    Reader reader(opened.volume);
    std::string error;
    CHECK(opened.volume.walk(reader, error));
    CHECK_EQ(reader.errors, "");
    CHECK_CONTAINS(reader.text, std::string("\n") + row.file + "\tfile\t");
  }
}

TEST("apfs volumes check only the hashes of the data that is read") {
  // The hash of the first 16 KiB of the content is wrong.
  Opened opened("sealed-compressed-data-changed");
  const VolumeEntry file = opened.entries()["packed"];
  REQUIRE(file.size == 70000);
  REQUIRE(file.hashes.ranges.size() == 5);
  Bytes buffer(70000);
  std::string error;
  CHECK(!opened.volume.readFile(file, 16383, buffer.data(), 1, error));
  CHECK_CONTAINS(error, "offset 0 does not match");
  CHECK(!opened.volume.readFile(file, 16383, buffer.data(), 2, error));
  CHECK(opened.volume.readFile(file, 16384, buffer.data(), 70000 - 16384,
                               error));
  CHECK(opened.volume.readFile(file, 69999, buffer.data(), 1, error));
}

TEST("apfs volumes check the bytes behind the end of a sealed file") {
  // They are in the last block, and the hash covers them.
  Opened opened("sealed-flat");
  const VolumeEntry file = opened.entries()["dir/a"];
  REQUIRE(file.extents.size() == 1);
  Bytes changed = opened.fixture.input;
  changed[static_cast<size_t>(file.extents[0].start) * 4096 + 4095] ^= 1;
  archive::MemorySource source(changed);
  Container container;
  ApfsVolume volume;
  std::string error;
  REQUIRE(container.open(source, error) == OPENED);
  REQUIRE(volume.open(container, container.volumes()[0], error) == OPENED);
  uint8_t byte;
  CHECK(!volume.readFile(file, 0, &byte, 1, error));
  CHECK_CONTAINS(error, "does not match its hash");
}

TEST("apfs volumes read resource forks") {
  for (const char *name : {"plain", "sealed"}) {
    ut::Context context(name);
    Opened opened(name);
    std::map<std::string, VolumeEntry> entries = opened.entries();
    std::string error;

    // Embedded in the attribute.
    const VolumeEntry &only = entries["rsrc/only"];
    REQUIRE(only.rsrcSize == 13);
    Bytes small(13);
    CHECK(opened.volume.readResourceFork(only, 0, small.data(), 13, error));
    CHECK_EQ(std::string(small.begin(), small.end()), "resource only");
    CHECK(!opened.volume.readResourceFork(only, 13, small.data(), 1, error));

    // A data stream, in one piece and byte by byte over a boundary.
    const VolumeEntry &fork = entries["rsrc/fork"];
    REQUIRE(fork.rsrcSize == 70000);
    CHECK_EQ(fork.rsrcHashes.present(), std::string(name) == "sealed");
    Bytes whole(70000);
    REQUIRE(opened.volume.readResourceFork(fork, 0, whole.data(), whole.size(),
                                           error));

    for (uint64_t at = 16380; at < 16390; at++) {
      uint8_t byte;
      REQUIRE(opened.volume.readResourceFork(fork, at, &byte, 1, error));
      CHECK_EQ(byte, whole[static_cast<size_t>(at)]);
    }

    CHECK(!opened.volume.readResourceFork(fork, 69999, whole.data(), 2, error));

    // The compressed data as it is stored: the header of a resource fork.
    const VolumeEntry &packed = entries["zip/zlib-rsrc"];
    REQUIRE(packed.rsrcSize > 16);
    CHECK(!packed.rsrcHashes.present());
    CHECK(opened.volume.readResourceFork(packed, 0, small.data(), 4, error));
    CHECK(Bytes(small.begin(), small.begin() + 4) == Bytes({0, 0, 1, 0}));

    CHECK_EQ(entries["docs/readme.txt"].rsrcSize, 0u);
  }
}

TEST("apfs volumes refuse reads that do not fit and links that are none") {
  Opened opened("plain");
  std::map<std::string, VolumeEntry> entries = opened.entries();
  const VolumeEntry &file = entries["docs/readme.txt"];
  const VolumeEntry &link = entries["links/sym"];
  std::string error;
  std::string target;
  uint8_t bytes[8];
  CHECK(!opened.volume.readFile(file, file.size, bytes, 1, error));
  CHECK(!opened.volume.readFile(file, file.size + 1, bytes, 0, error));
  CHECK(!opened.volume.readFile(file, UINT64_MAX, bytes, 2, error));
  CHECK(opened.volume.readFile(file, file.size, bytes, 0, error));
  CHECK(!opened.volume.readLink(file, target, error));
  CHECK(opened.volume.readLink(link, target, error));
  CHECK_EQ(target, "first");
  CHECK(opened.volume.readFile(link, 1, bytes, 4, error));
  CHECK_EQ(std::string(bytes, bytes + 4), "irst");

  CHECK(!opened.volume.readFile(entries["dataless"], 0, bytes, 1, error));
  CHECK_CONTAINS(error, "not in the image");
}

TEST("apfs volume walk can skip a directory, stop and run again") {
  struct Collect : public image::VolumeVisitor {
    Action entry(const VolumeEntry &e) override {
      paths.push_back(e.path);

      if (e.path == "many" || e.path == "deep")
        return SKIP;

      return e.path == "names" ? STOP : CONTINUE;
    }

    std::vector<std::string> paths;
  };

  Opened opened("small-nodes");

  for (int i = 0; i < 2; i++) {
    Collect collect;
    std::string error;
    REQUIRE(opened.volume.walk(collect, error));
    REQUIRE(!collect.paths.empty());
    CHECK_EQ(collect.paths.back(), "names");
    CHECK_EQ(std::count(collect.paths.begin(), collect.paths.end(), "many"), 1);
    CHECK_EQ(std::count(collect.paths.begin(), collect.paths.end(),
                        "many/file-0000"),
             0);
    CHECK_EQ(std::count(collect.paths.begin(), collect.paths.end(), "deep/d0"),
             0);
  }
}

TEST("apfs volume walk stops at an entry of a directory below the root") {
  struct Collect : public image::VolumeVisitor {
    Action entry(const VolumeEntry &e) override {
      paths += e.path + "\n";
      return e.path == "a/f" ? STOP : CONTINUE;
    }

    std::string paths;
  } collect;

  TwoDirectories opened;
  std::string error;
  CHECK(opened.volume.walk(collect, error));
  CHECK_EQ(collect.paths, "a\na/f\n");
}

// An application was cutting the file when the system stopped, so that its
// size and extents do not agree. No image of macOS with one was seen.
TEST("apfs volumes list a file that was being cut, but do not read it") {
  harness::apfs::Record file = TwoDirectories::makeFile();
  file.value[96] = 5; // the type of the only extended field
  file.value[98] = 8; // its size
  file.value.resize(108);
  file.value[94] = 8; // the size of all fields
  TwoDirectories opened(file);
  std::map<std::string, VolumeEntry> entries;
  struct Collect : public image::VolumeVisitor {
    explicit Collect(std::map<std::string, VolumeEntry> &entries)
        : entries(entries) {}

    Action entry(const VolumeEntry &e) override {
      entries[e.path] = e;
      return CONTINUE;
    }

    std::map<std::string, VolumeEntry> &entries;
  } collect(entries);

  std::string error;
  CHECK(opened.volume.walk(collect, error));
  CHECK_CONTAINS(entries.at("a/f").unreadable, "was being cut");
  CHECK_EQ(entries.at("b/f").unreadable, "");
  uint8_t bytes[4096];
  CHECK(opened.volume.readFile(entries.at("b/f"), 0, bytes, 4096, error));
  CHECK_EQ(bytes[4095], harness::apfs::DataBlock + 1);
}

TEST("apfs volumes have limits for one walk") {
  ApfsVolume::Limits limits;

  // 250 directories below the root.
  limits.depth = 250;
  CHECK_EQ(walkWithLimits("deep-250", limits), "");
  limits.depth = 249;
  CHECK_CONTAINS(walkWithLimits("deep-250", limits), "nested too deeply");

  // 5000 entries with names of 5 bytes, each with 16 bytes more, and the
  // entries of the root above them.
  limits = ApfsVolume::Limits();
  limits.directoryBytes = 5000 * 21 + 1000;
  CHECK_EQ(walkWithLimits("wide-directory", limits), "");
  limits.directoryBytes = 5000 * 21;
  CHECK_EQ(walkWithLimits("wide-directory", limits),
           "'wide': the directory has too many entries");

  // The directories above one count too, those beside it do not.
  limits.directoryBytes = 249 * 17 + 18;
  CHECK_EQ(walkWithLimits("deep-250", limits), "");
  limits.directoryBytes--;
  CHECK_CONTAINS(walkWithLimits("deep-250", limits), "too many entries");

  // Two directories beside each other: 17 bytes for each entry.
  for (size_t bytes : {3 * 17, 3 * 17 - 1}) {
    struct Count : public image::VolumeVisitor {
      Action entry(const VolumeEntry &) override { return CONTINUE; }
    } count;

    TwoDirectories opened;
    limits.directoryBytes = bytes;
    opened.volume.setLimits(limits);
    std::string error;
    CHECK_EQ(opened.volume.walk(count, error), bytes == 3 * 17);
  }

  // One extent for each of the 11 files that are not compressed and for the
  // resource fork, and 4 attributes.
  limits = ApfsVolume::Limits();
  limits.records = 16;
  CHECK_EQ(walkWithLimits("snapshots", limits), "");
  limits.records--;
  CHECK_CONTAINS(walkWithLimits("snapshots", limits), "too many extents");
}

TEST("apfs volumes can be read by several threads while they are walked") {
  Opened opened("sealed");
  const std::map<std::string, VolumeEntry> entries = opened.entries();
  std::vector<const VolumeEntry *> files;
  std::map<std::string, std::string> hashes;
  std::string error;

  for (const auto &item : entries) {
    if (item.second.type == VolumeEntry::FILE) {
      files.push_back(&item.second);
      hashes[item.first] =
          harness::hashContent(opened.volume, item.second, 1 << 20, error);
    }
  }

  REQUIRE(files.size() > 300);
  std::atomic<size_t> next(0);
  std::atomic<int> failures(0);
  platform::Thread threads[4];

  for (platform::Thread &thread : threads) {
    thread.start([&]() {
      for (size_t i = next++; i < files.size(); i = next++) {
        std::string reason;

        if (harness::hashContent(opened.volume, *files[i], 3000, reason) !=
            hashes.at(files[i]->path))
          failures++;
      }
    });
  }

  harness::VolumeLister lister(opened.volume);
  const bool ok = opened.volume.walk(lister, error);

  for (platform::Thread &thread : threads)
    thread.join();

  CHECK(ok);
  CHECK_EQ(lister.text, harness::expectedListing(opened.fixture.expected));
  CHECK_EQ(failures.load(), 0);
}
