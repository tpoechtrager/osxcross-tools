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

#include "common/formats/image/sparse.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

namespace {

void put32(Bytes &data, size_t at, uint32_t value) {
  for (int i = 0; i < 4; ++i)
    data[at + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
}

void put64(Bytes &data, size_t at, uint64_t value) {
  put32(data, at, static_cast<uint32_t>(value >> 32));
  put32(data, at + 4, static_cast<uint32_t>(value));
}

Bytes makeNode(size_t size) {
  Bytes node(size, 0);
  const char *const magic = "sprs";
  std::copy(magic, magic + 4, node.begin());
  return node;
}

// The bytes of the band 'number' (from 1) of 'bytes' bytes.
Bytes bandData(uint32_t number, size_t bytes) {
  return Bytes(bytes, static_cast<uint8_t>(number * 7 + 1));
}

// A .sparseimage of 'sectors' sectors with one sector per band, which stores
// the bands 'numbers' (from 1) in this order, with further index parts as
// they are needed.
Bytes makeImage(uint32_t sectors, const std::vector<uint32_t> &numbers) {
  Bytes image;
  size_t node = 0, nextField = 0, done = 0;

  do {
    const bool first = image.empty();
    const size_t table = first ? 64 : 56;
    const size_t slots = (4096 - table) / 4;
    node = image.size();

    if (!first)
      put64(image, nextField, node);

    Bytes header = makeNode(4096);

    if (first) {
      put32(header, 4, 3);
      put32(header, 8, 1);
      put32(header, 12, 1);
      put32(header, 16, sectors);
    }

    const size_t count = std::min(slots, numbers.size() - done);

    for (size_t i = 0; i < count; ++i)
      put32(header, table + 4 * i, numbers[done + i]);

    image.insert(image.end(), header.begin(), header.end());
    nextField = node + (first ? 20 : 12);

    for (size_t i = 0; i < count; ++i) {
      const Bytes band = bandData(numbers[done + i], 512);
      image.insert(image.end(), band.begin(), band.end());
    }

    done += count;
  } while (done < numbers.size());

  return image;
}

Bytes readAll(const image::SparseImage &image) {
  Bytes data(static_cast<size_t>(image.size()), 0xee);
  std::string error;
  REQUIRE(image.read(0, data.data(), data.size(), error));
  return data;
}

// The disk that makeImage() of these bands shows.
Bytes diskOf(uint32_t sectors, const std::vector<uint32_t> &numbers) {
  Bytes disk(sectors * 512ull, 0);

  for (uint32_t number : numbers) {
    const Bytes band = bandData(number, 512);
    std::copy(band.begin(), band.end(), disk.begin() + (number - 1) * 512);
  }

  return disk;
}

std::string openError(const Bytes &data) {
  const archive::MemorySource source(data);
  image::SparseImage image;
  std::string error;
  return image.open(source, error) ? "" : error;
}

const char *const Info =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<plist version=\"1.0\"><dict>\n"
    "<key>band-size</key><integer>1024</integer>\n"
    "<key>diskimage-bundle-type</key>\n"
    "<string>com.apple.diskimage.sparsebundle</string>\n"
    "<key>size</key><integer>4608</integer>\n"
    "</dict></plist>\n";

// A bundle of five bands of 1024 bytes, the last with 512: band 1 is whole,
// band 3 has 100 bytes, band 4 is the short last one.
std::string makeBundle(const std::string &name) {
  const std::string dir = ut::tmpDir() + "/" + name;
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/bands"));
  REQUIRE(ut::writeFile(dir + "/Info.plist", Info));
  REQUIRE(ut::writeFile(dir + "/token", ""));
  REQUIRE(ut::writeFile(dir + "/bands/1", std::string(1024, 'a')));
  REQUIRE(ut::writeFile(dir + "/bands/3", std::string(100, 'b')));
  REQUIRE(ut::writeFile(dir + "/bands/4", std::string(512, 'c')));
  REQUIRE(ut::writeFile(dir + "/bands/.DS_Store", "x"));
  return dir;
}

std::string bundleError(const std::string &dir) {
  image::SparseImage image;
  std::string error;
  return image.openBundle(dir, error) ? "" : error;
}

} // unnamed namespace

TEST("a sparse image shows its bands and zeros for the others") {
  const std::vector<uint32_t> numbers = {5, 1, 9};
  Bytes data = makeImage(10, numbers);
  const archive::MemorySource source(data);
  image::SparseImage image;
  std::string error;
  CHECK(image::SparseImage::detect(source));
  REQUIRE(image.open(source, error));
  CHECK_EQ(image.size(), 5120u);
  CHECK_EQ(image.getBandSize(), 512u);
  CHECK_EQ(image.getBandCount(), 10u);
  CHECK_EQ(image.getStoredBandCount(), 3u);
  CHECK(readAll(image) == diskOf(10, numbers));

  // A part across two bands, and behind the end.
  uint8_t part[2];
  REQUIRE(image.read(511, part, 2, error));
  CHECK_EQ(part[0], 8u);
  CHECK_EQ(part[1], 0u);
  CHECK(!image.read(5119, part, 2, error));
  CHECK_EQ(error, "read behind the end of the disk");

  // A band that the file has only in part ends with zeros.
  data.resize(data.size() - 512 + 3);
  const archive::MemorySource cut(data);
  image::SparseImage partial;
  REQUIRE(partial.open(cut, error));
  const Bytes disk = readAll(partial);
  CHECK_EQ(disk[8 * 512 + 2], 64u);
  CHECK_EQ(disk[8 * 512 + 3], 0u);
}

TEST("a sparse image with several index parts is read") {
  std::vector<uint32_t> numbers;

  for (uint32_t i = 2100; i > 0; --i)
    numbers.push_back(i);

  const Bytes data = makeImage(2100, numbers);
  const archive::MemorySource source(data);
  image::SparseImage image;
  std::string error;
  REQUIRE(image.open(source, error));
  CHECK_EQ(image.getStoredBandCount(), 2100u);
  CHECK(readAll(image) == diskOf(2100, numbers));
}

TEST("damaged sparse images are refused") {
  const Bytes good = makeImage(10, {1, 2});
  Bytes data = good;
  put32(data, 4, 2);
  CHECK_EQ(openError(data), "unsupported version of the sparse image: 2");

  data = good;
  put32(data, 8, 0);
  CHECK_EQ(openError(data), "the size of the bands is not supported: 0 bytes");

  data = good;
  put32(data, 8, 0xffffffffu);
  CHECK(openError(data).find("size of the bands") != std::string::npos);

  data = good;
  put32(data, 16, 0);
  CHECK_EQ(openError(data), "the size of the disk is not supported: 0 bytes");

  data = good;
  put32(data, 16, 0xffffffffu);
  CHECK(openError(data).find("size of the disk") != std::string::npos);

  data = good;
  put32(data, 68, 11);
  CHECK_EQ(openError(data), "the index names band 11 of a disk with 10 bands");

  data = good;
  put32(data, 68, 1);
  CHECK_EQ(openError(data), "the index names band 1 twice");

  data = good;
  put32(data, 72, 3);
  CHECK_EQ(openError(data), "band 3 is behind the end of the file");

  data = good;
  data.resize(100);
  CHECK_EQ(openError(data), "not a sparse image");

  data = good;
  put64(data, 20, 4096);
  CHECK_EQ(openError(data), "the index continues at a wrong offset: 4096");
  put64(data, 20, ~uint64_t(0));
  CHECK(openError(data).find("wrong offset") != std::string::npos);
}

TEST("a chain of index parts cannot loop or leave the file") {
  std::vector<uint32_t> numbers;

  for (uint32_t i = 1; i <= 2100; ++i)
    numbers.push_back(i);

  const Bytes good = makeImage(2100, numbers);
  const size_t second = 4096 + 1008 * 512;
  const size_t third = second + 4096 + 1010 * 512;

  // Back to the second part, to itself and into the bands.
  for (uint64_t next : {uint64_t(second), uint64_t(third),
                        uint64_t(third + 4096)}) {
    Bytes data = good;
    put64(data, third + 12, next);
    CHECK_EQ(openError(data), "the index continues at a wrong offset: " +
                                  std::to_string(next));
  }

  Bytes data = good;
  data[second] = 'x';
  CHECK_EQ(openError(data), "no index at offset " + std::to_string(second));

  data = good;
  put32(data, second + 56, 1);
  CHECK_EQ(openError(data), "the index names band 1 twice");
}

TEST("an encrypted disk image is refused") {
  Bytes data(8192, 0);
  const std::string magic = "encrcdsa";
  std::copy(magic.begin(), magic.end(), data.begin());
  CHECK(image::SparseImage::isEncrypted(archive::MemorySource(data)));
  CHECK_EQ(openError(data), "encrypted disk images are not supported");

  const std::string dir = makeBundle("encrypted.sparsebundle");
  REQUIRE(ut::writeFile(dir + "/token", "encrcdsa and more"));
  CHECK_EQ(bundleError(dir), "encrypted disk images are not supported");
}

TEST("a sparse bundle shows its bands and zeros for the others") {
  const std::string dir = makeBundle("good.sparsebundle");
  image::SparseImage image;
  std::string error;
  REQUIRE(image.openBundle(dir, error));
  CHECK(image.isBundle());
  CHECK_EQ(image.size(), 4608u);
  CHECK_EQ(image.getBandCount(), 5u);
  CHECK_EQ(image.getStoredBandCount(), 3u);

  Bytes want(4608, 0);
  std::fill(want.begin() + 1024, want.begin() + 2048, 'a');
  std::fill(want.begin() + 3072, want.begin() + 3172, 'b');
  std::fill(want.begin() + 4096, want.end(), 'c');
  CHECK(readAll(image) == want);
  // Again, from the files that are open already.
  CHECK(readAll(image) == want);
}

TEST("damaged sparse bundles are refused") {
  std::string dir = makeBundle("damaged.sparsebundle");
  REQUIRE(ut::writeFile(dir + "/bands/5", "x"));
  CHECK_EQ(bundleError(dir), "bands/5 is behind the end of the disk");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(ut::writeFile(dir + "/bands/01", "x"));
  CHECK_EQ(bundleError(dir), "bands/01 is not named as a band");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(ut::writeFile(dir + "/bands/0", std::string(1025, 'x')));
  CHECK_EQ(bundleError(dir), "bands/0 is larger than a band");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(ut::makeSymlink("1", dir + "/bands/2"));
  CHECK_EQ(bundleError(dir), "bands/2 is not a regular file");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(mkfifo((dir + "/bands/2").c_str(), 0600) == 0);
  CHECK_EQ(bundleError(dir), "bands/2 is not a regular file");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(ut::makeDirs(dir + "/bands/sub"));
  CHECK_EQ(bundleError(dir), "bands/sub is not a regular file");

  dir = makeBundle("damaged.sparsebundle");
  ut::removeAll(dir + "/bands");
  REQUIRE(ut::makeSymlink(".", dir + "/bands"));
  CHECK_EQ(bundleError(dir), "cannot open bands/");

  dir = makeBundle("damaged.sparsebundle");
  REQUIRE(rename((dir + "/Info.plist").c_str(), (dir + "/other").c_str()) == 0);
  REQUIRE(ut::makeSymlink("other", dir + "/Info.plist"));
  CHECK_EQ(bundleError(dir), "cannot read Info.plist");

  for (const std::string &change :
       {std::string("band-size"), std::string("size</key>"),
        std::string("diskimage.sparsebundle")}) {
    dir = makeBundle("damaged.sparsebundle");
    std::string info = Info;
    info.replace(info.find(change), 1, "X");
    REQUIRE(ut::writeFile(dir + "/Info.plist", info));
    CHECK_EQ(bundleError(dir),
             "Info.plist does not describe a sparse bundle");
  }

  // A band that goes away after the bundle was opened.
  dir = makeBundle("damaged.sparsebundle");
  image::SparseImage image;
  std::string error;
  REQUIRE(image.openBundle(dir, error));
  REQUIRE(unlink((dir + "/bands/1").c_str()) == 0);
  uint8_t byte;
  CHECK(!image.read(1024, &byte, 1, error));
  CHECK_EQ(error, "cannot open bands/1");
}
