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

#include "common/formats/image/hfs-disk.h"

#include <algorithm>
#include <memory>

#include "common/base/util/file.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

namespace {

// The paths of the volume, sorted.
class Paths : public image::HfsVisitor {
public:
  Action entry(const image::HfsEntry &e) override {
    paths.push_back(e.path);
    return CONTINUE;
  }

  std::vector<std::string> paths;
};

// The first column of the expected listing of the fixture (its paths).
std::vector<std::string> expectedPaths(const harness::Case &entry) {
  std::vector<std::string> paths;
  const std::string text(entry.expected.begin(), entry.expected.end());

  for (size_t start = 0; start < text.size();) {
    const size_t end = text.find('\n', start);
    paths.push_back(text.substr(start, text.find('\t', start) - start));
    start = end + 1;
  }

  std::sort(paths.begin(), paths.end());
  return paths;
}

harness::Case hfsxCase() {
  for (const harness::Case &entry : harness::loadCases("hfsplus")) {
    if (entry.name == "hfsx")
      return entry;
  }

  REQUIRE(false);
  return harness::Case();
}

harness::Case diskCase(const std::string &name) {
  for (const harness::Case &entry : harness::loadCases("hfsdisk")) {
    if (entry.name == name)
      return entry;
  }

  REQUIRE(false);
  return harness::Case();
}

// What the volume of the fixture shows: the volume, its bytes through the
// partition source, the files and the content of one of them.
void checkVolume(image::HfsDisk &disk, const Bytes &volumeBytes) {
  REQUIRE(disk.isOpen());
  CHECK_EQ(disk.volume().volumeName(), "Fixture");
  CHECK(disk.volume().isCaseSensitive());
  CHECK_EQ(disk.partitionSource().size(), volumeBytes.size());

  Bytes bytes(volumeBytes.size());
  std::string error;
  REQUIRE(disk.partitionSource().read(0, bytes.data(), bytes.size(), error));
  CHECK(bytes == volumeBytes);

  Paths paths;
  REQUIRE(disk.volume().walk(paths, error));
  std::sort(paths.paths.begin(), paths.paths.end());
  CHECK(paths.paths == expectedPaths(hfsxCase()));
}

// The content of "CASE" through an HfsFileSource.
void checkFileSource(image::HfsDisk &disk) {
  struct Find : public image::HfsVisitor {
    Action entry(const image::HfsEntry &e) override {
      if (e.path != "CASE")
        return CONTINUE;

      found = e;
      return STOP;
    }

    image::HfsEntry found;
  } find;

  std::string error;
  REQUIRE(disk.volume().walk(find, error));
  REQUIRE(find.found.path == "CASE");
  image::HfsFileSource source(disk.volume(), find.found);
  CHECK_EQ(source.size(), 10u);

  uint8_t buffer[16];
  REQUIRE(source.read(4, buffer, 6, error));
  CHECK_EQ(std::string(reinterpret_cast<char *>(buffer), 6), "upper\n");
  REQUIRE(source.read(10, buffer, 0, error));
  CHECK(!source.read(5, buffer, 6, error));
  CHECK_EQ(error, "a read beyond the end of CASE");
  CHECK(!source.read(11, buffer, 0, error));
  CHECK(!source.read(UINT64_MAX, buffer, 1, error));
}

} // unnamed namespace

TEST("a disk finds the volume behind a partition without one") {
  const harness::Case disk = diskCase("apm");
  const harness::Case hfsx = hfsxCase();
  archive::MemorySource source(disk.input);
  image::HfsDisk hfs;
  std::string error;
  CHECK(!hfs.isOpen());
  REQUIRE(hfs.open(source, error) == image::HfsDisk::OPENED);
  CHECK_EQ(hfs.partition().scheme, "apm");
  CHECK_EQ(hfs.partition().type, "Apple_HFS");
  CHECK_EQ(hfs.partition().name, "Macintosh");
  CHECK_EQ(hfs.partition().offset, 64u * 512);
  CHECK_EQ(hfs.partition().size, hfsx.input.size());
  checkVolume(hfs, hfsx.input);
  checkFileSource(hfs);
}

TEST("a disk without a partition table is one partition") {
  const harness::Case hfsx = hfsxCase();
  archive::MemorySource source(hfsx.input);
  image::HfsDisk hfs;
  std::string error;
  REQUIRE(hfs.open(source, error) == image::HfsDisk::OPENED);
  CHECK_EQ(hfs.partition().scheme, "none");
  CHECK_EQ(hfs.partition().offset, 0u);
  checkVolume(hfs, hfsx.input);
}

TEST("a disk opens a UDIF image that the caller owns") {
  const harness::Case image = diskCase("udif");
  archive::MemorySource file(image.input);
  image::UdifImage udif(1u << 20);
  std::string error;
  REQUIRE(udif.open(file, error));
  image::HfsDisk hfs;
  REQUIRE(hfs.open(udif, error) == image::HfsDisk::OPENED);
  CHECK_EQ(hfs.partition().scheme, "apm");
  checkVolume(hfs, hfsxCase().input);
  checkFileSource(hfs);
}

TEST("a disk opens a UDIF file and owns it") {
  const harness::Case image = diskCase("udif");
  const std::string path = ut::tmpDir() + "/hfs-disk.dmg";
  REQUIRE(util::writeFile(path, image.input));
  std::unique_ptr<image::HfsDisk> hfs(new image::HfsDisk);
  std::string error;
  REQUIRE(hfs->openFile(path, error, 1u << 20) == image::HfsDisk::OPENED);
  CHECK_EQ(hfs->partition().scheme, "apm");
  checkVolume(*hfs, hfsxCase().input);
  checkFileSource(*hfs);

  // The members go in the order of their lifetimes (checked by ASan).
  hfs.reset();
}

TEST("a disk without an HFS volume reports the volume error") {
  for (const char *name : {"apm-no-volume", "udif-no-volume"}) {
    ut::Context context(name);
    const harness::Case disk = diskCase(name);
    CHECK(!disk.ok);
    archive::MemorySource file(disk.input);
    image::UdifImage udif(1u << 20);
    std::string error;
    const bool isUdif = std::string(name) == "udif-no-volume";
    const archive::Source *source = &file;

    if (isUdif) {
      REQUIRE(udif.open(file, error));
      source = &udif;
    }

    // The message is the one of the volume in the last partition.
    std::vector<image::Partition> partitions;
    REQUIRE(image::readPartitions(*source, partitions, error));
    REQUIRE(partitions.size() == 3u);
    archive::SliceSource last(*source, partitions.back().offset,
                              partitions.back().size);
    image::HfsVolume volume;
    std::string expected;
    REQUIRE(!volume.open(last, expected));
    CHECK(!expected.empty());

    image::HfsDisk hfs;
    CHECK(hfs.open(*source, error) == image::HfsDisk::NO_VOLUME);
    CHECK_EQ(error, expected);
    CHECK(!hfs.isOpen());
  }
}

TEST("opening a disk from a file reports a file, volume or UDIF error") {
  image::HfsDisk hfs;
  std::string error;
  CHECK(hfs.openFile(ut::tmpDir() + "/missing.dmg", error) ==
        image::HfsDisk::SOURCE_ERROR);
  CHECK_CONTAINS(error, "missing.dmg");
  CHECK(!hfs.isOpen());

  const std::string plain = ut::tmpDir() + "/plain.dmg";
  REQUIRE(util::writeFile(plain, Bytes(4096, 7)));
  CHECK(hfs.openFile(plain, error) == image::HfsDisk::SOURCE_ERROR);
  CHECK(!error.empty());
  CHECK(!hfs.isOpen());

  const std::string empty = ut::tmpDir() + "/no-volume.dmg";
  REQUIRE(util::writeFile(empty, diskCase("udif-no-volume").input));
  CHECK(hfs.openFile(empty, error) == image::HfsDisk::NO_VOLUME);
  CHECK(!error.empty());
  CHECK(!hfs.isOpen());

  // The failed attempts left the disk empty: it opens a good file.
  const std::string good = ut::tmpDir() + "/good.dmg";
  REQUIRE(util::writeFile(good, diskCase("udif").input));
  REQUIRE(hfs.openFile(good, error) == image::HfsDisk::OPENED);
  checkVolume(hfs, hfsxCase().input);
}

TEST("a disk with an unreadable partition table fails and can be reused") {
  class Failing : public archive::Source {
  public:
    uint64_t size() const override { return 1 << 20; }
    bool read(uint64_t, uint8_t *, size_t, std::string &error) const override {
      error = "read failed";
      return false;
    }
  } failing;

  image::HfsDisk hfs;
  std::string error;
  CHECK(hfs.open(failing, error) == image::HfsDisk::PARTITION_ERROR);
  CHECK_EQ(error, "read failed");
  CHECK(!hfs.isOpen());

  const harness::Case disk = diskCase("apm");
  archive::MemorySource source(disk.input);
  REQUIRE(hfs.open(source, error) == image::HfsDisk::OPENED);
  checkVolume(hfs, hfsxCase().input);
}

TEST("a disk that is open refuses a second open") {
  const harness::Case disk = diskCase("apm");
  archive::MemorySource source(disk.input);
  image::HfsDisk hfs;
  std::string error;
  REQUIRE(hfs.open(source, error) == image::HfsDisk::OPENED);
  CHECK(hfs.open(source, error) == image::HfsDisk::ALREADY_OPEN);
  CHECK(hfs.openFile(ut::tmpDir() + "/missing.dmg", error) ==
        image::HfsDisk::ALREADY_OPEN);
  // The volume is still the first one.
  checkVolume(hfs, hfsxCase().input);
}
