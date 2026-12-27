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

// Why getUdifDisk() refuses the image, or nothing.
std::string refusal(const Bytes &image) {
  archive::MemorySource file(image);
  image::UdifImage reader;
  std::string error;
  REQUIRE(reader.open(file, error));
  image::Disk disk;
  return image::getUdifDisk(file, reader, disk, error) ? "" : error;
}

// Why getRawDisk() refuses the bytes, or nothing.
std::string rawRefusal(const Bytes &raw, bool force = false) {
  std::string error;
  return takes(raw, nullptr, &error, force) ? "" : error;
}

// Sets the CRCs of the two GPT headers and entry arrays of 'disk' anew.
void sealGpt(Bytes &disk) {
  for (size_t at : {size_t(512), disk.size() - 512}) {
    uint8_t *header = &disk[at];
    const size_t entries =
        static_cast<size_t>(util::readLE64(header + 72)) * 512;
    const size_t length =
        size_t(util::readLE32(header + 80)) * util::readLE32(header + 84);
    util::writeLE32(header + 88,
                    compress::crc32(0, &disk[entries], length));
    util::writeLE32(header + 16, 0);
    util::writeLE32(header + 16,
                    compress::crc32(0, header, util::readLE32(header + 12)));
  }
}

// A disk with two partitions of 16 sectors from 64 and 96 on, described by an
// MBR or by an Apple partition map.
Bytes partitioned(bool apm) {
  Bytes disk = pattern(128, 2);
  std::fill_n(disk.begin(), 64 * 512, 0);
  std::fill(disk.begin() + 112 * 512, disk.end(), 0);

  if (!apm) {
    for (int i = 0; i < 2; ++i) {
      uint8_t *entry = &disk[446 + 16 * i];
      entry[4] = 0xaf;
      util::writeLE32(entry + 8, 64 + 32 * i);
      util::writeLE32(entry + 12, 16);
    }

    disk[510] = 0x55;
    disk[511] = 0xaa;
    return disk;
  }

  memcpy(&disk[0], "ER", 2);
  util::writeBE16(&disk[2], 512);
  util::writeBE32(&disk[4], 128);
  const uint32_t starts[3] = {1, 64, 96};
  const uint32_t counts[3] = {63, 16, 16};

  for (int i = 0; i < 3; ++i) {
    uint8_t *entry = &disk[(i + 1) * 512];
    memcpy(entry, "PM", 2);
    util::writeBE32(entry + 4, 3);
    util::writeBE32(entry + 8, starts[i]);
    util::writeBE32(entry + 12, counts[i]);
    memcpy(entry + 16, "part", 4);
    memcpy(entry + 48, i == 0 ? "Apple_partition_map" : "Apple_Free", 10);
  }

  return disk;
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

TEST("block tables have to cover the disk and their sectors") {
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
  disk.sectors = 24;
  CHECK_EQ(refusal(writeImage(disk)), "sectors that no block table covers");

  disk.parts[1].sector = 8;
  disk.sectors = 16;
  const Bytes whole = writeImage(disk);
  CHECK_EQ(refusal(whole), "");

  // More sectors in the trailer than the tables have.
  for (uint64_t sectors : {uint64_t(15), uint64_t(17), uint64_t(1) << 40}) {
    Bytes other = whole;
    udif::setSectorCount(&other[other.size() - udif::TrailerSize], sectors);
    CHECK_EQ(refusal(other),
             "the number of sectors does not match the block tables");
  }
}

TEST("a reader that opens another image forgets the one before") {
  const Bytes small = pattern(8, 1);
  const Bytes large = pattern(16, 9);
  archive::MemorySource first(small), second(large);
  image::Disk disk;
  image::DiskPart part;
  part.contents = &first;
  disk.parts.push_back(part);
  disk.sectors = 8;
  const Bytes one = writeImage(disk);
  disk.parts[0].contents = &second;
  disk.sectors = 16;
  const Bytes two = writeImage(disk);
  image::UdifImage reader;
  std::string error;
  Bytes bytes(8 * 512);
  archive::MemorySource a(one), b(two);
  REQUIRE(reader.open(a, error));
  REQUIRE(reader.read(0, bytes.data(), bytes.size(), error));
  REQUIRE(reader.open(b, error));
  bytes.resize(16 * 512);
  REQUIRE(reader.read(0, bytes.data(), bytes.size(), error));
  CHECK(bytes == large);
}

TEST("block tables with the same number are numbered anew") {
  harness::requirePython();
  const Volume volume;

  for (image::DiskLayout layout : {image::LAYOUT_GPT, image::LAYOUT_NONE}) {
    image::Disk disk = volume.layOut(layout);
    const int first = layout == image::LAYOUT_GPT ? -1 : 0;

    for (image::DiskPart &part : disk.parts)
      part.id = 7;

    const Bytes image = writeImage(disk);
    archive::MemorySource file(image);
    image::UdifImage reader;
    std::string error;
    REQUIRE(reader.open(file, error));
    image::Disk again;
    REQUIRE(image::getUdifDisk(file, reader, again, error));

    // Only one table of a disk without partitions, whose number can stay.
    for (size_t i = 0; i < again.parts.size(); ++i)
      CHECK_EQ(again.parts[i].id, again.parts.size() == 1
                                      ? 7
                                      : first + static_cast<int>(i));
  }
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
  CHECK_EQ(error, "damaged or missing backup partition table");
  damaged = gpt;
  damaged[512 + 60] ^= 1;
  CHECK(!takes(damaged, nullptr, &error));
  CHECK_EQ(error, "damaged primary partition table");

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

TEST("a GPT has to be intact in both copies") {
  const Volume volume;
  const Bytes gpt = writeRaw(volume.layOut(image::LAYOUT_GPT));
  const size_t backup = gpt.size() - 512;
  const size_t backupEntries = static_cast<size_t>(
      util::readLE64(&gpt[backup + 72]) * 512);
  const std::string primary = "damaged primary partition table";
  const std::string other = "damaged or missing backup partition table";

  Bytes disk = gpt;
  disk[2 * 512 + 40] ^= 1; // an entry, not sealed
  CHECK_EQ(rawRefusal(disk), primary);
  disk = gpt;
  disk[backupEntries + 40] ^= 1;
  CHECK_EQ(rawRefusal(disk), other);
  // Without the primary header the copy still tells what the disk is.
  disk = gpt;
  disk[512] = 0;
  CHECK_EQ(rawRefusal(disk), primary);

  // Both sealed, but not the same.
  disk = gpt;
  disk[2 * 512 + 56] ^= 1; // the name
  sealGpt(disk);
  CHECK_EQ(rawRefusal(disk),
           "the primary and the backup partition table differ");

  // A partition beyond the disk, and one whose length overflows.
  for (uint64_t last : {uint64_t(gpt.size() / 512), UINT64_MAX}) {
    disk = gpt;
    util::writeLE64(&disk[2 * 512 + 40], last);
    util::writeLE64(&disk[backupEntries + 40], last);
    sealGpt(disk);
    CHECK_EQ(rawRefusal(disk), "a partition is outside of the disk");
  }

  disk = gpt;
  sealGpt(disk);
  CHECK(disk == gpt);

  // The copy uses the entries of the primary header, and a usable range that
  // reaches into the primary entries.
  const std::string place =
      "the partition table entries are in the wrong place";
  disk = gpt;
  util::writeLE64(&disk[backup + 72], 2);
  sealGpt(disk);
  CHECK_EQ(rawRefusal(disk), place);
  disk = gpt;
  util::writeLE64(&disk[512 + 40], 33);
  util::writeLE64(&disk[backup + 40], 33);
  sealGpt(disk);
  CHECK_EQ(rawRefusal(disk), place);
}

TEST("disks with an MBR or an Apple partition map are cut into regions") {
  harness::requirePython();

  for (bool apm : {false, true}) {
    ut::Context context(apm ? "APM" : "MBR");
    const Bytes raw = partitioned(apm);
    archive::MemorySource file(raw);
    image::Disk disk;
    std::string error;
    REQUIRE(image::getRawDisk(file, false, disk, error));
    CHECK(disk.partitioned);
    Bytes decoded;
    const std::string listing = check(writeImage(disk), decoded);
    CHECK(decoded == raw);
    CHECK_CONTAINS(listing, "variant=1");
    CHECK_CONTAINS(listing, "sector=64 sectors=16");
    CHECK_CONTAINS(listing, "sector=96 sectors=16");
    // The image as the source.
    Bytes sectors;
    copy(writeImage(disk), image::UDIF_BZIP2, &sectors);
    CHECK(sectors == raw);
  }
}

TEST("data behind a partitioned disk is not taken without force") {
  const Volume volume;
  const std::string behind =
      "data follows the end of the partitioned disk";

  for (const Bytes &disk :
       {writeRaw(volume.layOut(image::LAYOUT_GPT)), partitioned(false),
        partitioned(true)}) {
    Bytes longer = disk;
    longer.resize(disk.size() + 4096);

    // Zeros are padding, but not behind a GPT, whose copy ends the disk.
    const bool gpt = memcmp(&disk[512], "EFI PART", 8) == 0;
    CHECK_EQ(rawRefusal(longer),
             gpt ? "the file goes on behind the copy of the partition table"
                 : "");
    CHECK_EQ(rawRefusal(longer, true), "");
    longer.back() = 1;
    CHECK_EQ(rawRefusal(longer),
             gpt ? "the file goes on behind the copy of the partition table"
                 : behind);
    CHECK_EQ(rawRefusal(longer, true), "");
  }

  // An entry of the map that does not fit is not left out.
  Bytes apm = partitioned(true);
  util::writeBE32(&apm[3 * 512 + 12], 1000);
  CHECK_EQ(rawRefusal(apm), "damaged partition table");
}

TEST("what is left of a UDIF image is never a raw disk") {
  const Volume volume;
  const Bytes raw = writeRaw(volume.layOut(image::LAYOUT_GPT));
  const Bytes image = writeImage(volume.layOut(image::LAYOUT_GPT),
                                 image::UDIF_RAW);
  // Uncompressed: the sectors come first, then the list and the trailer.
  const Bytes mbr = partitioned(false);
  const std::string left = "it looks like a damaged UDIF image";
  const auto padded = [](Bytes bytes) {
    bytes.resize((bytes.size() + 511) / 512 * 512);
    return bytes;
  };
  const uint8_t *trailer = &image[image.size() - udif::TrailerSize];
  const size_t list = static_cast<size_t>(udif::getXmlOffset(trailer));
  const size_t listEnd = image.size() - udif::TrailerSize;

  // Cut inside the list, behind it and inside the trailer; a damaged magic;
  // data behind the trailer.
  std::vector<Bytes> cases;
  cases.push_back(Bytes(image.begin(),
                        image.begin() + (list / 512 + 2) * 512));
  cases.push_back(padded(Bytes(image.begin(), image.begin() + listEnd)));
  cases.push_back(padded(Bytes(image.begin(), image.begin() + listEnd + 8)));
  Bytes damaged = image;
  damaged[listEnd] = 'x';
  cases.push_back(padded(damaged));
  Bytes junk = padded(image);
  junk.resize(junk.size() + 4096, 'j');
  cases.push_back(junk);

  for (size_t i = 0; i < cases.size(); ++i) {
    ut::Context context(std::to_string(i));
    CHECK_EQ(rawRefusal(cases[i]), left);
    CHECK_EQ(rawRefusal(cases[i], true), left);
  }

  // An image as a file inside a disk is none of that.
  Bytes holds = pattern(4096, 4);
  std::copy(image.begin(), image.end(), holds.begin() + 200 * 512);
  std::fill(holds.begin() + 200 * 512 + image.size(), holds.end(), 0);
  holds.back() = 1;
  CHECK_EQ(rawRefusal(holds, true), "");
  CHECK_EQ(rawRefusal(raw), "");
}

TEST("an HFS+ volume that ends inside a block is recognized") {
  for (uint64_t sectors : {uint64_t(8193), uint64_t(8199)}) {
    image::HfsPlusWriter hfs;
    image::HfsVolumeOptions options;
    options.sectors = sectors;
    std::string error;
    REQUIRE(hfs.build(rootOnly(), options, error));
    Bytes bytes(static_cast<size_t>(hfs.size()));
    CHECK_EQ(bytes.size(), sectors * 512);
    REQUIRE(hfs.read(0, bytes.data(), bytes.size(), error));
    CHECK_EQ(rawRefusal(bytes), "");
  }
}

TEST("a raw disk that was written is compared with its source") {
  const Volume volume;
  const image::Disk disk = volume.layOut(image::LAYOUT_GPT);
  Bytes raw = writeRaw(disk);
  std::string error;
  CHECK(image::checkRawDisk(disk, archive::MemorySource(raw), error));
  raw[raw.size() / 2] ^= 1;
  CHECK(!image::checkRawDisk(disk, archive::MemorySource(raw), error));
  CHECK_EQ(error, "the raw disk differs from the source");
  raw.pop_back();
  CHECK(!image::checkRawDisk(disk, archive::MemorySource(raw), error));
  CHECK_EQ(error, "the raw disk has the wrong size");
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
