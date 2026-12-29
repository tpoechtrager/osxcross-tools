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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include <algorithm>
#include <string>
#include <vector>

#include "common/formats/image/udif.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using harness::Result;
using harness::runTool;

const size_t BandSize = 64 * 512;

// The disk of the fixture 'name', filled to a whole number of bands: that of a
// UDIF image, or the raw APFS container itself.
std::string fixtureDisk(const std::string &name) {
  std::string disk;
  REQUIRE(ut::readFile(harness::dataFile(name + ".in"), disk));

  if (name == "udif") {
    const std::vector<uint8_t> bytes(disk.begin(), disk.end());
    const archive::MemorySource file(bytes);
    image::UdifImage udif;
    std::string error;
    REQUIRE(udif.open(file, error));
    disk.assign(static_cast<size_t>(udif.size()), '\0');
    REQUIRE(udif.read(0, reinterpret_cast<uint8_t *>(&disk[0]), disk.size(),
                      error));
  }

  disk.resize((disk.size() + BandSize - 1) / BandSize * BandSize);
  return disk;
}

bool isZero(const std::string &data) {
  return data.find_first_not_of('\0') == std::string::npos;
}

void put32(std::string &data, size_t at, size_t value) {
  for (int i = 0; i < 4; ++i)
    data[at + i] = static_cast<char>(value >> (24 - 8 * i));
}

// A .sparseimage of 'disk' without its bands of zeros.
std::string makeImage(const std::string &disk) {
  std::string header(4096, '\0'), bands;
  header.replace(0, 4, "sprs");
  put32(header, 4, 3);
  put32(header, 8, BandSize / 512);
  put32(header, 12, 1);
  put32(header, 16, disk.size() / 512);
  size_t slot = 0;

  for (size_t i = 0; i < disk.size() / BandSize; ++i) {
    const std::string band = disk.substr(i * BandSize, BandSize);

    if (!isZero(band)) {
      put32(header, 64 + 4 * slot++, i + 1);
      bands += band;
    }
  }

  REQUIRE(slot <= 1008);
  return header + bands;
}

std::string makeBundle(const std::string &disk) {
  const std::string dir = ut::tmpDir() + "/disk.sparsebundle";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/bands"));
  REQUIRE(ut::writeFile(
      dir + "/Info.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>band-size</key><integer>" +
          std::to_string(BandSize) +
          "</integer><key>diskimage-bundle-type</key><string>"
          "com.apple.diskimage.sparsebundle</string><key>size</key><integer>" +
          std::to_string(disk.size()) + "</integer></dict></plist>\n"));

  for (size_t i = 0; i < disk.size() / BandSize; ++i) {
    const std::string band = disk.substr(i * BandSize, BandSize);
    char name[20];
    snprintf(name, sizeof(name), "%zx", i);

    if (!isZero(band))
      REQUIRE(ut::writeFile(dir + "/bands/" + name, band));
  }

  return dir;
}

} // unnamed namespace

TEST("sparse images and bundles are read like the disk that they hold") {
  for (const std::string &name : {std::string("udif"),
                                  std::string("apfs-raw")}) {
    const std::string disk = fixtureDisk(name);
    const std::string raw = ut::tmpDir() + "/disk.img";
    const std::string image = ut::tmpDir() + "/disk.sparseimage";
    REQUIRE(ut::writeFile(raw, disk));
    REQUIRE(ut::writeFile(image, makeImage(disk)));
    const std::string bundle = makeBundle(disk);
    const Result expected = runTool({"ls", "-s", raw});
    REQUIRE(expected.status == 0);
    // Not always 0: a disk may hold names that differ only in case, which not
    // every file system can take.
    const std::string out = ut::tmpDir() + "/out";
    ut::removeAll(out);
    const Result extracted = runTool({"x", raw, "-C", out});

    for (const std::string &input : {image, bundle}) {
      ut::Context context(name + " " + input);
      Result result = runTool({"ls", "-s", input});
      CHECK_EQ(result.status, 0);
      CHECK_EQ(result.out, expected.out);

      result = runTool({"info", input});
      CHECK_EQ(result.status, 0);
      CHECK(result.out.find(input == image ? "format: sparse image\n"
                                           : "format: sparse bundle\n") !=
            std::string::npos);

      ut::removeAll(out);
      result = runTool({"x", input, "-C", out});
      CHECK_EQ(result.status, extracted.status);
      CHECK(ut::pathExists(out));
    }
  }
}

TEST("x does not write into the sparse bundle that it reads") {
  const std::string bundle = makeBundle(fixtureDisk("udif"));

  for (const std::string &target :
       {bundle, bundle + "/out", bundle + "/bands/a/b"}) {
    const Result result = runTool({"x", bundle, "-C", target});
    CHECK_EQ(result.status, 1);
    CHECK(result.err.find("cannot extract into the sparse bundle itself") !=
          std::string::npos);
  }

  CHECK(!ut::pathExists(bundle + "/out"));
}

TEST("encrypted disk images and other directories are refused") {
  const std::string image = ut::tmpDir() + "/encrypted.sparseimage";
  REQUIRE(ut::writeFile(image, "encrcdsa" + std::string(8000, 'x')));
  Result result = runTool({"ls", image});
  CHECK_EQ(result.status, 4);
  CHECK(result.err.find("encrypted disk images are not supported") !=
        std::string::npos);

  result = runTool({"ls", ut::tmpDir()});
  CHECK_EQ(result.status, 3);
  CHECK(result.err.find("a directory that is no sparse bundle") !=
        std::string::npos);
}
