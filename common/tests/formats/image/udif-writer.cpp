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

// The images of the writers of GPT and UDIF are read by UdifImage and by
// scripts/udif-check.py, which shares nothing with them. The volume is not a
// file system, as the writers know nothing about one.

#include "common/formats/image/udif-writer.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/image/gpt-writer.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif-checksum.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Sectors of the volume with known contents: data that compresses, zeros,
// data that does not, and a range that is not used.
const size_t Compressible = 3000;
const size_t Zeros = 4096;
const size_t Noise = 2048;
const size_t Unused = 5000;
const size_t Tail = 8;
const size_t VolumeSectors = Compressible + Zeros + Noise + Unused + Tail;

Bytes makeContents() {
  Bytes bytes(VolumeSectors * image::SectorSize);
  size_t at = 0;

  for (; at < Compressible * image::SectorSize; ++at)
    bytes[at] = static_cast<uint8_t>("disk image "[at % 11]);

  at += Zeros * image::SectorSize;
  uint32_t state = 1;

  for (size_t i = 0; i < Noise * image::SectorSize; ++i, ++at) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    bytes[at] = static_cast<uint8_t>(state >> 24);
  }

  at += Unused * image::SectorSize;

  for (; at < bytes.size(); ++at)
    bytes[at] = 0x5a;

  return bytes;
}

const Bytes &contents() {
  static const Bytes Contents = makeContents();
  return Contents;
}

// The contents, read more slowly at some places, so that the workers finish
// out of order.
class SlowSource : public archive::Source {
public:
  uint64_t size() const override { return contents().size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    std::this_thread::sleep_for(
        std::chrono::microseconds((offset >> 20) % 3 * 2000));
    memcpy(buffer, contents().data() + offset, count);
    return true;
  }
};

image::DiskVolume volume(const archive::Source &source) {
  image::DiskVolume result;
  result.contents = &source;
  result.partitionType = "01234567-89ab-cdef-0123-456789abcdef";
  result.udifType = "Test_FS";
  const uint64_t begin = (Compressible + Zeros + Noise) * image::SectorSize;
  const image::ByteRange unused = {begin,
                                   begin + Unused * image::SectorSize};
  result.freeRanges.push_back(unused);
  return result;
}

image::GptIds ids() {
  image::GptIds result;

  for (int i = 0; i < 16; ++i) {
    result.disk[i] = static_cast<uint8_t>(i);
    result.partition[i] = static_cast<uint8_t>(0xf0 + i);
  }

  return result;
}

image::Disk layOut(const image::DiskVolume &from, image::DiskLayout layout,
                   uint64_t sectors = 0) {
  image::Disk disk;
  std::string error;
  REQUIRE(image::layOutDisk(from, layout, sectors, ids(), disk, error));
  return disk;
}

Bytes write(const image::Disk &disk,
            const image::UdifWriterOptions &options) {
  compress::MemorySink sink;
  std::string error;
  REQUIRE(image::writeUdif(disk, options, sink, error));
  return sink.bytes;
}

image::UdifWriterOptions options(uint32_t compression, int level = 1,
                                 unsigned threads = 4) {
  image::UdifWriterOptions result;
  result.compression = compression;
  result.level = level;
  result.threads = threads;
  return result;
}

// The listing of udif-check.py and the disk that it decodes.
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

// All bytes of the disk as UdifImage reads them.
Bytes decode(const Bytes &image) {
  archive::MemorySource file(image);
  image::UdifImage reader;
  std::string error;
  REQUIRE(reader.open(file, error));
  Bytes disk(static_cast<size_t>(reader.size()));
  REQUIRE(reader.read(0, disk.data(), disk.size(), error));
  return disk;
}

// The volume as an image gives it back: zeros where nothing is stored.
Bytes expected() {
  Bytes bytes = contents();
  const size_t begin = (Compressible + Zeros + Noise) * image::SectorSize;
  std::fill_n(bytes.begin() + begin, Unused * image::SectorSize, 0);
  return bytes;
}

image::ChecksumResult verify(const Bytes &image,
                             std::string *reason = nullptr) {
  archive::MemorySource file(image);
  image::UdifImage reader;
  std::string error;
  REQUIRE(reader.open(file, error));
  const image::ChecksumResult result =
      image::verifyUdif(file, reader, 4, error);

  if (reason)
    *reason = error;

  return result;
}

Bytes part(const Bytes &disk, uint64_t sector, uint64_t sectors) {
  return Bytes(disk.begin() + sector * image::SectorSize,
               disk.begin() + (sector + sectors) * image::SectorSize);
}

} // unnamed namespace

TEST("a disk image with a GPT is read back and checks out") {
  const SlowSource source;
  const image::DiskVolume from = volume(source);
  const image::Disk disk = layOut(from, image::LAYOUT_GPT);
  CHECK_EQ(disk.sectors, VolumeSectors + 76);
  const Bytes written = write(disk, options(image::UDIF_ZLIB));
  Bytes raw;
  const std::string listing = check(written, raw);
  CHECK_CONTAINS(listing, "variant=1\n");
  CHECK_CONTAINS(listing, "table -1 sector=0 sectors=1 types=");
  CHECK_CONTAINS(listing,
                 "name=Protective Master Boot Record (MBR : 0)\n");
  CHECK_CONTAINS(listing, "name=GPT Header (Primary GPT Header : 1)\n");
  CHECK_CONTAINS(listing,
                 "name=GPT Partition Data (Primary GPT Table : 2)\n");
  CHECK_CONTAINS(listing, "table 2 sector=34 sectors=6 types=ignore "
                          "name= (Apple_Free : 3)\n");
  CHECK_CONTAINS(listing, "table 3 sector=40 sectors=14152 "
                          "types=zlib,zero,raw,ignore "
                          "name=disk image (Test_FS : 4)\n");
  CHECK_CONTAINS(listing, "name= (Apple_Free : 5)\n");
  CHECK_CONTAINS(listing,
                 "name=GPT Partition Data (Backup GPT Table : 6)\n");
  CHECK_CONTAINS(listing, "name=GPT Header (Backup GPT Header : 7)\n");
  CHECK(part(raw, 40, VolumeSectors) == expected());
  CHECK(decode(written) == raw);

  archive::MemorySource file(raw);
  std::vector<image::Partition> partitions;
  std::string error;
  REQUIRE(image::readPartitions(file, partitions, error));
  REQUIRE(partitions.size() == 1);
  CHECK_EQ(partitions[0].scheme, "gpt");
  CHECK_EQ(partitions[0].type, from.partitionType);
  CHECK_EQ(partitions[0].name, "disk image");
  CHECK_EQ(partitions[0].offset, 40u * 512);
  CHECK_EQ(partitions[0].size, VolumeSectors * 512);
}

TEST("the checksums of a disk image are verified") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_GPT);
  Bytes written = write(disk, options(image::UDIF_ZLIB));
  CHECK_EQ(verify(written), image::CHECKSUM_VALID);
  CHECK_EQ(verify(write(disk, options(image::UDIF_RAW))),
           image::CHECKSUM_VALID);

  // A byte of a stored block: of the noise, which is raw.
  Bytes damaged = written;
  uint8_t trailer[udif::TrailerSize];
  memcpy(trailer, &written[written.size() - sizeof(trailer)], sizeof(trailer));
  damaged[static_cast<size_t>(udif::getDataForkLength(trailer)) - 100] ^= 1;
  CHECK_EQ(verify(damaged), image::CHECKSUM_INVALID);

  // The master checksum.
  damaged = written;
  damaged[damaged.size() - sizeof(trailer) + udif::MasterChecksumField + 11] ^=
      1;
  CHECK_EQ(verify(damaged), image::CHECKSUM_INVALID);

  // Another type, and none.
  damaged = written;
  damaged[damaged.size() - sizeof(trailer) + udif::MasterChecksumField + 3] = 4;
  std::string error;
  CHECK_EQ(verify(damaged, &error), image::CHECKSUM_UNSUPPORTED);
  CHECK_EQ(error, "the checksum type 4 is not supported");

  // A checksum of the data fork, which the writer does not set.
  damaged = written;
  const size_t fork =
      static_cast<size_t>(udif::getDataForkLength(trailer));
  udif::setChecksumCRC32(&damaged[damaged.size() - sizeof(trailer)],
                         udif::DataChecksumField,
                         compress::crc32(0, damaged.data(), fork));
  CHECK_EQ(verify(damaged), image::CHECKSUM_VALID);
  udif::setChecksumCRC32(&damaged[damaged.size() - sizeof(trailer)],
                         udif::DataChecksumField, 1);
  CHECK_EQ(verify(damaged), image::CHECKSUM_INVALID);
}

namespace {

// An image of one raw sector for each of the given tables, with these types
// of their checksums, and with the one of the image over those that have one.
// With 'zeros' the blocks are zero blocks of that many sectors instead.
Bytes makeImage(const std::vector<uint32_t> &types, bool dataChecksum,
                uint64_t zeros = 0) {
  const Bytes sector(image::SectorSize, 7);
  const uint64_t sectors = zeros ? zeros : 1;
  const uint32_t sectorChecksum =
      zeros ? compress::crc32Zeros(0, zeros * image::SectorSize)
            : compress::crc32(0, sector.data(), sector.size());
  Bytes image;
  std::vector<uint32_t> checksums;
  plist::Value list = plist::makeArray();

  for (size_t i = 0; i < types.size(); ++i) {
    Bytes table = {'m', 'i', 's', 'h'};
    util::appendBE32(table, 1);
    util::appendBE64(table, i * sectors); // the first sector
    util::appendBE64(table, sectors);
    table.resize(64);
    util::appendBE32(table, types[i]);
    util::appendBE32(table, types[i] ? 32 : 0);
    util::appendBE32(table, types[i] ? sectorChecksum : 0);
    table.resize(200);
    util::appendBE32(table, 2); // the blocks

    for (const uint32_t type : {uint32_t(image::UDIF_RAW),
                                uint32_t(image::UDIF_END)}) {
      const bool raw = type == image::UDIF_RAW;
      util::appendBE32(table, raw && zeros ? image::UDIF_ZERO : type);
      util::appendBE32(table, 0);
      util::appendBE64(table, raw ? 0 : sectors);
      util::appendBE64(table, raw ? sectors : 0);
      util::appendBE64(table,
                       image.size() + (raw || zeros ? 0 : sector.size()));
      util::appendBE64(table, raw && !zeros ? sector.size() : 0);
    }

    plist::Value entry = plist::makeDict();
    entry.set("Data", plist::makeData(util::toString(table)));
    entry.set("ID", plist::makeString(std::to_string(i)));
    list.append(entry);

    if (!zeros)
      image.insert(image.end(), sector.begin(), sector.end());

    if (types[i])
      checksums.push_back(sectorChecksum);
  }

  plist::Value fork = plist::makeDict();
  fork.set("blkx", list);
  plist::Value root = plist::makeDict();
  root.set("resource-fork", fork);
  const std::string xml = plist::writeXML(root);
  uint8_t trailer[udif::TrailerSize];
  udif::initialize(trailer);
  udif::setDataForkLength(trailer, image.size());
  udif::setXmlOffset(trailer, image.size());
  udif::setXmlLength(trailer, xml.size());
  udif::setChecksumCRC32(trailer, udif::MasterChecksumField,
                         image::getMasterChecksum(checksums));

  if (dataChecksum)
    udif::setChecksumCRC32(trailer, udif::DataChecksumField,
                           compress::crc32(0, image.data(), image.size()));

  udif::setImageVariant(trailer, 2);
  udif::setSectorCount(trailer, types.size() * sectors);
  image.insert(image.end(), xml.begin(), xml.end());
  image.insert(image.end(), trailer, trailer + sizeof(trailer));
  return image;
}

} // unnamed namespace

// The checksum of the image is valid in all of these, also over no table.
TEST("a disk image is not valid without checksums of its contents") {
  std::string error;
  CHECK_EQ(verify(makeImage({2, 2}, false)), image::CHECKSUM_VALID);
  CHECK_EQ(verify(makeImage({0, 0}, false), &error),
           image::CHECKSUM_UNSUPPORTED);
  CHECK_EQ(error, "the image has no checksum");
  CHECK_EQ(verify(makeImage({2, 0}, false), &error),
           image::CHECKSUM_UNSUPPORTED);
  CHECK_EQ(error, "not all of the image has a checksum");
  // The checksum of the data fork covers every table.
  CHECK_EQ(verify(makeImage({0, 0}, true)), image::CHECKSUM_VALID);
  CHECK_EQ(verify(makeImage({2, 0}, true)), image::CHECKSUM_VALID);
}

// 4 EiB of zeros, which would take years to hash byte by byte.
TEST("a huge zero block is verified at once") {
  CHECK_EQ(verify(makeImage({2}, false, uint64_t(1) << 53)),
           image::CHECKSUM_VALID);
}

namespace {

// Fails the reads of the first 'length' bytes once 'fail' is set.
class UnreadableSource : public archive::Source {
public:
  UnreadableSource(const Bytes &bytes, size_t length)
      : fail(false), bytes(bytes), length(length) {}

  uint64_t size() const override { return bytes.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &error) const override {
    if (fail && offset < length) {
      error = "cannot read the file";
      return false;
    }

    return archive::MemorySource(bytes).read(offset, buffer, count, error);
  }

  bool fail;

private:
  const Bytes &bytes;
  size_t length;
};

} // unnamed namespace

TEST("a read failure is told apart from a damaged disk image") {
  for (bool dataChecksum : {false, true}) {
    const Bytes written = makeImage({2}, dataChecksum);
    UnreadableSource file(written, image::SectorSize);
    image::UdifImage reader;
    std::string error;
    REQUIRE(reader.open(file, error));
    file.fail = true;
    CHECK_EQ(image::verifyUdif(file, reader, 4, error),
             image::CHECKSUM_UNREADABLE);
    CHECK_EQ(error, "cannot read the file");
  }
}

TEST("a disk image without a partition map") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  CHECK_EQ(disk.sectors, VolumeSectors);
  const Bytes written = write(disk, options(image::UDIF_ZLIB, 9));
  Bytes raw;
  const std::string listing = check(written, raw);
  CHECK_CONTAINS(listing, "variant=2\ntable 0 sector=0 sectors=14152 "
                          "types=zlib,zero,raw,ignore "
                          "name=whole disk (Test_FS : 0)\n");
  CHECK(raw == expected());
}

TEST("raw, xz and level 0 disk images") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  Bytes raw;

  CHECK_CONTAINS(check(write(disk, options(image::UDIF_RAW)), raw),
                 "types=raw,zero,ignore ");
  CHECK(raw == expected());
  CHECK_CONTAINS(check(write(disk, options(image::UDIF_ZLIB, 0)), raw),
                 "types=raw,zero,ignore ");
  CHECK(raw == expected());
  CHECK_CONTAINS(check(write(disk, options(image::UDIF_LZMA)), raw),
                 "types=xz,zero,raw,ignore ");
  CHECK(raw == expected());
}

TEST("bzip2 disk images") {
  harness::requirePython();
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  const Bytes written = write(disk, options(image::UDIF_BZIP2));
  Bytes raw;
  // Python's bz2 reads the blocks; the noise does not get smaller.
  CHECK_CONTAINS(check(written, raw), "types=bzip2,zero,raw,ignore ");
  CHECK(raw == expected());
  CHECK(decode(written) == expected());
  CHECK_EQ(verify(written), image::CHECKSUM_VALID);
  // bzip2 takes no level and the threads do not matter.
  CHECK(write(disk, options(image::UDIF_BZIP2, 0, 1)) == written);
}

TEST("LZFSE disk images") {
  if (!compress::lzfseAvailable())
    SKIP("built without LZFSE");

  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  const Bytes written = write(disk, options(image::UDIF_LZFSE));
  CHECK(written.size() < contents().size() / 2);
  CHECK(decode(written) == expected());
  CHECK(write(disk, options(image::UDIF_LZFSE, 0)) == written);
}

TEST("a disk image is compressed with zlib unless told otherwise") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  Bytes raw;
  CHECK_CONTAINS(check(write(disk, image::UdifWriterOptions()), raw),
                 "types=zlib,zero,raw,ignore ");
  CHECK(raw == expected());

  compress::MemorySink sink;
  std::string error;
  // Zero and ignore are block types, not compressions.
  for (uint32_t type : {uint32_t(image::UDIF_ZERO),
                        uint32_t(image::UDIF_IGNORE), 99u}) {
    CHECK(!image::writeUdif(disk, options(type), sink, error));
    CHECK_EQ(error, "unknown compression of a disk image");
  }
}

TEST("the threads do not change a disk image") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_GPT);
  const Bytes one = write(disk, options(image::UDIF_ZLIB, 1, 1));
  CHECK(write(disk, options(image::UDIF_ZLIB, 1, 8)) == one);
}

TEST("the progress of a disk image ends at its size") {
  const SlowSource source;
  const image::Disk disk = layOut(volume(source), image::LAYOUT_GPT);
  image::UdifWriterOptions with = options(image::UDIF_ZLIB);
  uint64_t last = 0;
  uint64_t all = 0;
  bool grows = true;
  with.progress = [&](uint64_t done, uint64_t total) {
    grows = grows && done > last;
    last = done;
    all = total;
  };
  write(disk, with);
  CHECK(grows);
  CHECK_EQ(last, disk.sectors * 512);
  CHECK_EQ(all, disk.sectors * 512);
}

TEST("the sectors of the volume of a disk of a given size") {
  CHECK_EQ(image::getVolumeSectors(image::LAYOUT_NONE, 1000), 1000u);
  CHECK_EQ(image::getVolumeSectors(image::LAYOUT_GPT, 72), 0u);
  CHECK_EQ(image::getVolumeSectors(image::LAYOUT_GPT, 80), 0u);
  CHECK_EQ(image::getVolumeSectors(image::LAYOUT_GPT, 81), 8u);
  // As hdiutil of macOS 27 lays out -size 10m.
  CHECK_EQ(image::getVolumeSectors(image::LAYOUT_GPT, 20480), 20400u);
}

TEST("a disk of a given size has free sectors behind the volume") {
  const SlowSource source;
  const image::DiskVolume from = volume(source);
  // 7 free sectors, and none.
  for (uint64_t sectors : {VolumeSectors + 80, VolumeSectors + 73}) {
    const image::Disk disk = layOut(from, image::LAYOUT_GPT, sectors);
    Bytes raw;
    const std::string listing =
        check(write(disk, options(image::UDIF_ZLIB)), raw);
    CHECK_EQ(raw.size(), sectors * 512);
    CHECK_CONTAINS(listing, sectors == VolumeSectors + 80
                                ? "name= (Apple_Free : 5)\n"
                                : "name=GPT Header (Backup GPT Header : "
                                  "6)\n");
  }

  image::Disk disk;
  std::string error;
  CHECK(!image::layOutDisk(from, image::LAYOUT_GPT, VolumeSectors + 81,
                           ids(), disk, error));
  CHECK_EQ(error, "the volume does not fit the disk");
}

namespace {

// Raw data of any size: every 8 bytes hold their offset.
class CountingSource : public archive::Source {
public:
  explicit CountingSource(uint64_t length) : length(length) {}

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    for (size_t i = 0; i < count; i += 8) {
      const uint64_t value = offset + i + 1;
      memcpy(buffer + i, &value, 8);
    }

    return true;
  }

private:
  uint64_t length;
};

// Keeps only what follows the first 'skip' bytes.
class TailSink : public compress::Sink {
public:
  explicit TailSink(uint64_t skip) : skip(skip), written(0) {}

  bool write(const uint8_t *data, size_t size) override {
    const uint64_t from = skip > written ? skip - written : 0;

    if (from < size)
      tail.insert(tail.end(), data + from, data + size);

    written += size;
    return true;
  }

  uint64_t skip;
  uint64_t written;
  Bytes tail;
};

// The image that a TailSink took: the data of a raw image without a
// partition map is the disk itself.
class Reassembled : public archive::Source {
public:
  Reassembled(const archive::Source &data, const TailSink &sink)
      : data(data), sink(sink) {}

  uint64_t size() const override { return sink.written; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &error) const override {
    if (offset >= sink.skip) {
      memcpy(buffer, &sink.tail[static_cast<size_t>(offset - sink.skip)],
             count);
      return true;
    }

    return data.read(offset, buffer, count, error);
  }

private:
  const archive::Source &data;
  const TailSink &sink;
};

class FailingSource : public archive::Source {
public:
  uint64_t size() const override { return 1 << 20; }

  bool read(uint64_t, uint8_t *, size_t, std::string &error) const override {
    error = "cannot read the source";
    return false;
  }
};

class FailingSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return false; }
};

} // unnamed namespace

TEST("a disk image above 4 GiB") {
  const uint64_t size = (uint64_t(4) << 30) + (8u << 20);
  const CountingSource source(size);
  const image::Disk disk = layOut(volume(source), image::LAYOUT_NONE);
  // The free range of volume() is inside of the disk and stays.
  image::Disk full = disk;
  full.parts[0].freeRanges.clear();
  TailSink sink(size);
  std::string error;
  REQUIRE(image::writeUdif(full, options(image::UDIF_RAW), sink, error));
  REQUIRE(sink.written > size);

  uint8_t trailer[udif::TrailerSize];
  memcpy(trailer, &sink.tail[sink.tail.size() - sizeof(trailer)],
         sizeof(trailer));
  CHECK_EQ(udif::getSectorCount(trailer), size / 512);

  const Reassembled file(source, sink);
  image::UdifImage reader;
  REQUIRE(reader.open(file, error));
  CHECK_EQ(reader.size(), size);
  Bytes read(4096);
  Bytes original(4096);
  REQUIRE(reader.read(size - 4096, read.data(), read.size(), error));
  REQUIRE(source.read(size - 4096, original.data(), original.size(), error));
  CHECK(read == original);
}

TEST("the failures of writing a disk image") {
  std::string error;
  compress::MemorySink memory;

  const FailingSource unreadable;
  image::DiskVolume broken = volume(unreadable);
  broken.freeRanges.clear();
  CHECK(!image::writeUdif(layOut(broken, image::LAYOUT_GPT),
                          options(image::UDIF_ZLIB), memory, error));
  CHECK_EQ(error, "cannot read the source");

  const SlowSource source;
  FailingSink full;
  CHECK(!image::writeUdif(layOut(volume(source), image::LAYOUT_GPT),
                          options(image::UDIF_ZLIB), full, error));
  CHECK_EQ(error, "cannot write the disk image");

  const CountingSource huge(uint64_t(2) << 40);
  CHECK(!image::writeUdif(layOut(volume(huge), image::LAYOUT_GPT),
                          options(image::UDIF_ZLIB), memory, error));
  CHECK_EQ(error, "the disk is too large for a disk image");
}
