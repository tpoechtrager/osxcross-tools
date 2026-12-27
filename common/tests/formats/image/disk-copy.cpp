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


// getUdifDisk(), getRawDisk() and writeRawDisk(): the sectors of a disk come
// out as they went in. Images are checked with scripts/udif-check.py, which
// shares nothing with the code.

#include "common/formats/image/disk-copy.h"

#include <cstring>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/image/apfs/apfs-writer.h"
#include "common/formats/image/gpt-writer.h"
#include "common/formats/image/hfsplus-writer.h"
#include "common/formats/image/raw-writer.h"
#include "common/formats/image/udif-writer.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes pattern(size_t sectors, uint8_t seed) {
  Bytes bytes(sectors * image::SectorSize);

  for (size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = static_cast<uint8_t>(seed + i / 700);

  return bytes;
}

Bytes writeImage(const image::Disk &disk, uint32_t type = image::UDIF_ZLIB) {
  image::UdifWriterOptions options;
  options.compression = type;
  compress::MemorySink sink;
  std::string error;
  REQUIRE(image::writeUdif(disk, options, sink, error));
  return sink.bytes;
}

Bytes writeRaw(const image::Disk &disk) {
  compress::MemorySink sink;
  std::string error;
  REQUIRE(image::writeRawDisk(disk, nullptr, sink, error));
  return sink.bytes;
}

// The image written again from the image, and the sectors of both.
Bytes copy(const Bytes &image, uint32_t type, Bytes *sectors = nullptr) {
  archive::MemorySource file(image);
  image::UdifImage reader;
  std::string error;
  REQUIRE(reader.open(file, error));
  image::Disk disk;
  REQUIRE(image::getUdifDisk(file, reader, disk, error));

  if (sectors)
    *sectors = writeRaw(disk);

  return writeImage(disk, type);
}

std::string check(const Bytes &image, Bytes &disk) {
  const std::string path = ut::tmpDir() + "/image.dmg";
  const std::string raw = ut::tmpDir() + "/image.raw";
  REQUIRE(platform::writeFile(path, image));
  const std::string out =
      harness::runPython(
          std::string("import runpy, sys\n"
                      "sys.argv = ['udif-check'] + sys.argv[1:]\n"
                      "runpy.run_path(r'") +
              UT_COMMON_DIR "/tests/scripts/udif-check.py"
                            "', run_name='__main__')\n",
          {path, raw})
          .out;
  REQUIRE(platform::readFile(raw, disk));
  return out;
}

// The volume of a GPT disk, with a free range in its middle.
struct Volume {
  Volume()
      : bytes(pattern(4000, 3)), source(bytes), diskVolume() {
    const image::ByteRange unused = {1000 * 512, 2000 * 512};
    std::fill_n(bytes.begin() + unused.begin, unused.end - unused.begin, 0);
    diskVolume.contents = &source;
    diskVolume.partitionType = "01234567-89ab-cdef-0123-456789abcdef";
    diskVolume.udifType = "Test_FS";
    diskVolume.freeRanges.push_back(unused);
  }

  image::Disk layOut(image::DiskLayout layout) const {
    image::Disk disk;
    std::string error;
    REQUIRE(image::layOutDisk(diskVolume, layout, 0, image::GptIds(), disk,
                              error));
    return disk;
  }

  Bytes bytes;
  archive::MemorySource source;
  image::DiskVolume diskVolume;
};

std::vector<image::VolumeInputEntry> rootOnly() {
  image::VolumeInputEntry root;
  root.name = "test";
  return std::vector<image::VolumeInputEntry>(1, root);
}

// Whether getRawDisk() takes the bytes; 'name' is that of the part.
bool takes(const Bytes &raw, std::string *name = nullptr,
           std::string *reason = nullptr, bool force = false) {
  archive::MemorySource file(raw);
  image::Disk disk;
  std::string error;
  const bool ok = image::getRawDisk(file, force, disk, error);

  if (ok && name)
    *name = disk.parts.at(0).name;

  if (reason)
    *reason = error;

  return ok;
}

} // unnamed namespace

TEST("the disk of an image is the one that was written") {
  harness::requirePython();
  const Volume volume;

  for (image::DiskLayout layout : {image::LAYOUT_GPT, image::LAYOUT_NONE}) {
    const image::Disk disk = volume.layOut(layout);
    const Bytes original = writeImage(disk);
    Bytes before;
    const std::string listing = check(original, before);
    Bytes sectors;

    for (uint32_t type : {uint32_t(image::UDIF_ZLIB),
                          uint32_t(image::UDIF_BZIP2),
                          uint32_t(image::UDIF_RAW)}) {
      const Bytes again = copy(original, type, &sectors);
      Bytes after;
      const std::string other = check(again, after);
      CHECK(after == before);
      CHECK(sectors == before);
      // The same tables, names and ignored blocks.
      if (type == image::UDIF_ZLIB)
        CHECK_EQ(other, listing);
    }
  }
}

TEST("sectors that no block table covers stay zeros that are left out") {
  harness::requirePython();
  const Bytes first = pattern(8, 1);
  const Bytes second = pattern(8, 9);
  archive::MemorySource firstSource(first), secondSource(second);
  image::Disk disk;
  image::DiskPart part;
  part.name = "one";
  part.contents = &firstSource;
  disk.parts.push_back(part);
  part.name = "two";
  part.id = 1;
  part.sector = 16;
  part.contents = &secondSource;
  disk.parts.push_back(part);
  disk.sectors = 32;

  Bytes sectors;
  const Bytes again = copy(writeImage(disk), image::UDIF_ZLIB, &sectors);
  Bytes expected(32 * 512);
  memcpy(&expected[0], first.data(), first.size());
  memcpy(&expected[16 * 512], second.data(), second.size());
  CHECK(sectors == expected);
  Bytes raw;
  const std::string listing = check(again, raw);
  CHECK(raw == expected);
  CHECK_CONTAINS(listing, "sectors=8 types=ignore name= (Apple_Free : 1)\n");
  CHECK_CONTAINS(listing, "sector=24 sectors=8 types=ignore");

  std::string error;
  compress::MemorySink sink;
  CHECK(!image::writeRawDisk(disk, nullptr, sink, error));
  CHECK_EQ(error, "the parts of the disk have a gap");
}

TEST("raw disks are taken if they are recognized") {
  const Volume volume;
  Bytes gpt = writeRaw(volume.layOut(image::LAYOUT_GPT));
  std::string name, error;
  REQUIRE(takes(gpt, &name));
  CHECK_EQ(name, "Protective Master Boot Record (MBR : 0)");

  // Cut off, and with a damaged copy of the table.
  const Bytes shorter(gpt.begin(), gpt.end() - 512);
  CHECK(!takes(shorter, nullptr, &error));
  CHECK_EQ(error, "the disk is shorter than its partition table says");
  Bytes damaged = gpt;
  damaged[damaged.size() - 512 + 60] ^= 1;
  CHECK(!takes(damaged, nullptr, &error));
  CHECK_EQ(error, "damaged or missing copy of the partition table");
  damaged = gpt;
  damaged[512 + 60] ^= 1;
  CHECK(!takes(damaged, nullptr, &error));
  CHECK_EQ(error, "damaged partition table");

  image::HfsPlusWriter hfs;
  image::HfsVolumeOptions hfsOptions;
  REQUIRE(hfs.build(rootOnly(), hfsOptions, error));
  Bytes bytes(static_cast<size_t>(hfs.size()));
  REQUIRE(hfs.read(0, bytes.data(), bytes.size(), error));
  REQUIRE(takes(bytes, &name));
  CHECK_EQ(name, "whole disk (Apple_HFS : 0)");
  bytes.resize(bytes.size() - 4096);
  CHECK(!takes(bytes));

  image::ApfsWriter apfs;
  image::ApfsVolumeOptions apfsOptions;
  REQUIRE(apfs.build(rootOnly(), apfsOptions, error));
  bytes.resize(static_cast<size_t>(apfs.size()));
  REQUIRE(apfs.read(0, bytes.data(), bytes.size(), error));
  REQUIRE(takes(bytes, &name));
  CHECK_EQ(name, "whole disk (Apple_APFS : 0)");

  // An MBR with one partition.
  Bytes mbr(64 * 512);
  mbr[446 + 4] = 0xaf;
  util::writeLE32(&mbr[446 + 8], 1);
  util::writeLE32(&mbr[446 + 12], 63);
  mbr[510] = 0x55;
  mbr[511] = 0xaa;
  CHECK(takes(mbr));
  util::writeLE32(&mbr[446 + 12], 64);
  CHECK(!takes(mbr, nullptr, &error));
  CHECK_EQ(error, "damaged partition table");
}

TEST("a partitioned raw disk has a block table for each region") {
  harness::requirePython();
  const Volume volume;
  const image::Disk disk = volume.layOut(image::LAYOUT_GPT);
  const Bytes raw = writeRaw(disk);
  archive::MemorySource file(raw);
  image::Disk again;
  std::string error;
  REQUIRE(image::getRawDisk(file, false, again, error));
  CHECK(again.partitioned);
  Bytes decoded;
  const std::string listing = check(writeImage(again), decoded);
  CHECK(decoded == raw);

  // Those of the disk that was laid out; the volume is one table.
  REQUIRE(again.parts.size() == disk.parts.size());

  for (size_t i = 0; i < disk.parts.size(); ++i) {
    ut::Context context(disk.parts[i].name);
    CHECK_EQ(again.parts[i].sector, disk.parts[i].sector);
    CHECK_EQ(again.parts[i].id, disk.parts[i].id);
  }

  CHECK_CONTAINS(listing, "name= (Apple_Free : 3)\n");
  CHECK_CONTAINS(listing, "name=disk image (01234567-89ab-cdef-0123-"
                          "456789abcdef : 4)\n");
}

TEST("other files are raw disks only if forced") {
  const Bytes data = pattern(16, 5);
  std::string name, error;
  CHECK(!takes(data, nullptr, &error));
  CHECK_EQ(error, "no partition map, HFS+ volume or APFS container");
  REQUIRE(takes(data, &name, nullptr, true));
  CHECK_EQ(name, "whole disk (unknown partition : 0)");
  CHECK(!takes(Bytes(data.begin(), data.end() - 1), nullptr, &error, true));
  CHECK_EQ(error, "the size is not a whole number of sectors");
  CHECK(!takes(Bytes(), nullptr, &error, true));
}

TEST("encrypted, sparse, segmented and UDIF files are told apart") {
  const auto classify = [](const Bytes &bytes) {
    archive::MemorySource file(bytes);
    image::DiskFile type;
    std::string error;
    REQUIRE(image::classifyDiskFile(file, type, error));
    return type;
  };
  Bytes bytes(4096);
  CHECK_EQ(classify(bytes), image::DISK_OTHER);
  CHECK_EQ(classify(Bytes()), image::DISK_OTHER);
  memcpy(&bytes[0], "encrcdsa", 8);
  CHECK_EQ(classify(bytes), image::DISK_ENCRYPTED);
  memcpy(&bytes[0], "sprs\0\0\0\0", 8);
  CHECK_EQ(classify(bytes), image::DISK_SPARSE);
  bytes.assign(4096, 0);
  memcpy(&bytes[4096 - 8], "cdsaencr", 8);
  CHECK_EQ(classify(bytes), image::DISK_ENCRYPTED);
  bytes.assign(4096, 0);
  memcpy(&bytes[4096 - 512], "koly", 4);
  CHECK_EQ(classify(bytes), image::DISK_UDIF);
  bytes[4096 - 512 + 63] = 2; // the segment count
  CHECK_EQ(classify(bytes), image::DISK_SEGMENT);
}
