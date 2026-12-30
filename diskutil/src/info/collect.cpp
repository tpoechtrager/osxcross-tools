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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "info/collect.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/image/apfs/container.h"
#include "common/formats/image/disk-copy.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/partitions.h"
#include "info/image-format.h"

namespace info {

namespace {

const char *const Corrupted = "The disk image is corrupted";

struct Format {
  const char *name;
  const char *description;
  const char *compression;
};

// In the order of ImageFormat. Apple's tool does not take UDCO.
const Format Formats[] = {
    {"RAW", "RAW read-write image", nullptr},
    {"UDRO", "UDIF uncompressed read-only image", "raw"},
    {"UDCO", nullptr, nullptr},
    {"UDZO", "UDIF read-only compressed image (zlib)", "zlib"},
    {"UDBZ", "UDIF read-only compressed image (bzip2)", "bzip2"},
    {"ULFO", "UDIF read-only compressed image (lzfse)", "lzfse"},
    {"ULMO", "UDIF read-only compressed image (lzma)", "lzma"},
};

const struct {
  uint32_t type;
  const char *name;
} RunTypes[] = {
    {image::UDIF_ZERO, "zero"},    {image::UDIF_RAW, "raw"},
    {image::UDIF_IGNORE, "ignore"}, {image::UDIF_ZLIB, "zlib"},
    {image::UDIF_BZIP2, "bzip2"},  {image::UDIF_LZFSE, "lzfse"},
    {image::UDIF_LZMA, "lzma"},    {image::UDIF_END, "terminator"},
};

// The names that Apple's tool gives the types of partitions. A type of a GPT
// without one is shown as its GUID, another is left out.
const struct {
  const char *scheme;
  const char *type;
  const char *name;
} PartitionTypes[] = {
    {"gpt", "48465300-0000-11aa-aa11-00306543ecac", "Apple_HFS"},
    {"gpt", "7c3457ef-0000-11aa-aa11-00306543ecac", "Apple_APFS"},
    {"gpt", "426f6f74-0000-11aa-aa11-00306543ecac", "Apple_Boot"},
    {"gpt", "55465300-0000-11aa-aa11-00306543ecac", "Apple_UFS"},
    {"gpt", "52414944-0000-11aa-aa11-00306543ecac", "Apple_RAID"},
    {"gpt", "c12a7328-f81f-11d2-ba4b-00a0c93ec93b", "EFI"},
    {"gpt", "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", "Microsoft Basic Data"},
    {"mbr", "0x06", "DOS_FAT_16"},
    {"mbr", "0x07", "Windows_NTFS"},
    {"mbr", "0x0b", "DOS_FAT_32"},
    {"mbr", "0x83", "Linux"},
    {"mbr", "0xaf", "Apple_HFS"},
};

std::string toUpper(std::string text) {
  for (char &c : text) {
    if (c >= 'a' && c <= 'z')
      c = static_cast<char>(c - 'a' + 'A');
  }

  return text;
}

plist::Value makeNumber(uint64_t number) {
  return plist::makeInteger(static_cast<long long>(number));
}

std::string formatUuid(const std::string &bytes) {
  std::string text;

  for (size_t i = 0; i < 16; ++i) {
    char hex[3];
    snprintf(hex, sizeof(hex), "%02X",
             i < bytes.size() ? static_cast<uint8_t>(bytes[i]) : 0u);

    if (i == 4 || i == 6 || i == 8 || i == 10)
      text += '-';

    text += hex;
  }

  return text;
}

// The shortest text that reads back as the same number, as Apple's tool
// writes it.
std::string formatReal(double number) {
  char text[32];

  for (int precision = 1; precision <= 17; ++precision) {
    snprintf(text, sizeof(text), "%.*g", precision, number);

    if (strtod(text, nullptr) == number)
      break;
  }

  return text;
}

plist::Value makeRuns(const image::UdifImage &udif) {
  plist::Value runs = plist::makeArray();

  for (const image::UdifTable &table : udif.tables()) {
    for (const image::UdifBlock &block : table.entries) {
      const char *type = nullptr;

      for (const auto &known : RunTypes) {
        if (known.type == block.type)
          type = known.name;
      }

      // Comments: Apple's name for them is not known.
      if (!type)
        continue;

      plist::Value run = plist::makeDict();
      run.set("Compressed Length", makeNumber(block.length));
      run.set("Compressed Offset", makeNumber(block.offset));
      run.set("Reserved", makeNumber(block.comment));
      run.set("Sector Count", makeNumber(block.sectors));
      run.set("Start Offset", makeNumber(block.sector));
      run.set("Type", plist::makeString(type));
      runs.append(run);
    }
  }

  return runs;
}

// 'used' and 'name' are left out where null and empty.
void addPartition(plist::Value &partitions, const std::string &hint,
                  uint64_t size, const plist::Value *used,
                  const std::string *name) {
  plist::Value entry = plist::makeDict();
  entry.set("content-hint", plist::makeString(hint));
  entry.set("total-space", makeNumber(size));
  entry.set("used-space", used ? *used : plist::makeString("N/A"));

  if (name)
    entry.set("volume-name", plist::makeString(*name));

  partitions.append(entry);
}

// The container and its volumes. False if there is none.
bool addContainer(plist::Value &partitions, const archive::Source &source) {
  image::apfs::Container container;
  std::string error;

  if (!image::apfs::Container::detect(source) ||
      container.open(source, error) != image::apfs::OPENED)
    return false;

  const uint64_t size = container.blockCount() * container.blockSize();
  const std::string none = "N/A";
  addPartition(partitions, "Apple_APFS_Container", size, nullptr, &none);

  for (const image::apfs::VolumeInfo &volume : container.volumes()) {
    const plist::Value used =
        makeNumber(volume.allocatedBlocks * container.blockSize());
    addPartition(partitions, "Apple_APFS_Volume", size, &used, &volume.name);

    // A damaged volume can claim more than there is.
    if (volume.allocatedBlocks > container.blockCount())
      partitions.values.back().remove("used-space");
  }

  return true;
}

// The hint of a partition, false if Apple's name for its type is not known.
bool getHint(const image::Partition &partition, std::string &hint) {
  if (partition.scheme == "apm") {
    hint = partition.type;
    return true;
  }

  for (const auto &known : PartitionTypes) {
    if (partition.scheme == known.scheme && partition.type == known.type) {
      hint = known.name;
      return true;
    }
  }

  hint = toUpper(partition.type);
  return partition.scheme == "gpt";
}

bool addPartitions(const archive::Source &disk, plist::Value &partitions,
                   std::string &error) {
  std::vector<image::Partition> list;

  if (!image::readPartitions(disk, list, error, /*smallApmBlocks=*/true))
    return false;

  const std::string none = "N/A";
  const std::string scheme = list.empty() ? "none" : list[0].scheme;

  if (scheme == "gpt")
    addPartition(partitions, "GUID_partition_scheme", disk.size(), nullptr,
                 &none);
  else if (scheme == "apm")
    addPartition(partitions, "Apple_partition_scheme", disk.size(), nullptr,
                 &none);
  else if (scheme == "mbr")
    addPartition(partitions, "FDisk_partition_scheme", disk.size(), nullptr,
                 &none);

  for (const image::Partition &partition : list) {
    // Apple's tool does not list the free space of a map.
    if (partition.scheme == "apm" && partition.type == "Apple_Free")
      continue;

    const bool whole = partition.scheme == "none";
    std::string hint;
    const bool known = !whole && getHint(partition, hint);
    const archive::SliceSource slice(disk, partition.offset, partition.size);
    image::HfsVolume hfs;
    std::string ignored;
    const std::string *name = &none;

    if (whole || hint == "Apple_HFS" || hint == "Apple_HFSX") {
      if (hfs.open(slice, ignored))
        name = &hfs.volumeName();
    } else if (!known || hint == "DOS_FAT_16" || hint == "DOS_FAT_32" ||
               hint == "Windows_NTFS" || hint == "Microsoft Basic Data") {
      // They can have a file system whose name is not read here.
      name = nullptr;
    }

    addPartition(partitions, hint, partition.size, nullptr, name);

    if (!known && !whole)
      partitions.values.back().remove("content-hint");

    if (whole || hint == "Apple_APFS")
      addContainer(partitions, slice);
  }

  return true;
}

plist::Value makeSizes(uint64_t empty, uint64_t minimum, uint64_t total,
                       bool hasMaximum) {
  plist::Value sizes = plist::makeDict();
  sizes.set("Empty Bytes", makeNumber(empty));

  if (hasMaximum)
    sizes.set("Max Size Bytes", makeNumber(total));

  sizes.set("Min Size Bytes", makeNumber(minimum));
  sizes.set("Sector Count", makeNumber(total / image::SectorSize));
  sizes.set("Total Bytes", makeNumber(total));
  return sizes;
}

plist::Value makeEncryption() {
  plist::Value encryption = plist::makeDict();
  encryption.set("Is Encrypted", makeNumber(0));
  return encryption;
}

void addHead(plist::Value &facts, ImageFormat format) {
  facts.set("Image Format", plist::makeString(Formats[format].name));
  facts.set("Format Description",
            plist::makeString(Formats[format].description));
}

bool collectRaw(const archive::Source &file, plist::Value &facts,
                std::string &error) {
  if (file.size() == 0 || file.size() % image::SectorSize != 0) {
    error = Corrupted;
    return false;
  }

  addHead(facts, RAW);
  facts.set("Size Info",
            makeSizes(0, image::SectorSize, file.size(), false));
  facts.set("Encryption Info", makeEncryption());

  plist::Value partitions = plist::makeArray();

  if (!addPartitions(file, partitions, error))
    return false;

  facts.set("Partitions", partitions);
  return true;
}

bool collectUdif(const archive::Source &file, bool runs, plist::Value &facts,
                 std::string &error) {
  image::UdifImage udif;
  bool unsupported = false;

  if (runs)
    udif.keepEntries();

  if (!udif.open(file, error, &unsupported)) {
    if (!unsupported)
      error = std::string(Corrupted) + " (" + error + ")";

    return false;
  }

  // The checks of a conversion; the disk itself is not needed.
  image::Disk disk;

  if (!image::getUdifDisk(file, udif, disk, error)) {
    error = std::string(Corrupted) + " (" + error + ")";
    return false;
  }

  const ImageFormat format = getUdifFormat(udif);

  if (format == UDCO) {
    error = "The operation couldn\xe2\x80\x99t be completed. Operation not "
            "supported";
    return false;
  }

  uint64_t empty = 0;
  uint64_t compressed = 0;

  for (const image::UdifBlock &block : udif.blocks()) {
    compressed += block.length;

    if (block.type == image::UDIF_IGNORE)
      empty += block.sectors * image::SectorSize;
  }

  addHead(facts, format);

  plist::Value identity = plist::makeDict();
  identity.set("UUID", plist::makeString(formatUuid(udif.uuid())));
  facts.set("Identity Info", identity);
  facts.set("Size Info", makeSizes(empty, udif.size(), udif.size(), true));

  plist::Value compression = plist::makeDict();
  compression.set("Compressed Bytes", makeNumber(compressed));

  if (udif.size() > empty) {
    // Apple's tool computes it as a float, and writes a whole number as an
    // integer.
    const float ratio = static_cast<float>(compressed) /
                        static_cast<float>(udif.size() - empty);
    plist::Value value = plist::makeInteger(static_cast<long long>(ratio));

    if (static_cast<float>(static_cast<long long>(ratio)) != ratio) {
      value.type = plist::Value::REAL;
      value.string = formatReal(ratio);
    }

    compression.set("Compression Ratio", value);
  }

  compression.set("Compression Type",
                  plist::makeString(Formats[format].compression));
  facts.set("Compression Info", compression);
  facts.set("Encryption Info", makeEncryption());

  const udif::Checksum sum = udif.getMasterChecksum();

  // Apple's tool shows the value with its lowest byte first.
  if (sum.type == udif::ChecksumCRC32 && sum.bits == 32) {
    char text[16];
    snprintf(text, sizeof(text), "%02x %02x %02x %02x",
             sum.value & 0xff, (sum.value >> 8) & 0xff,
             (sum.value >> 16) & 0xff, (sum.value >> 24) & 0xff);
    plist::Value checksum = plist::makeDict();
    checksum.set("Checksum Type", plist::makeString("crc32"));
    checksum.set("Checksum Value", plist::makeString(text));
    facts.set("Master Checksum Info", checksum);
  }

  if (runs) {
    // Moved, as the list can be large.
    facts.keys.push_back("Runs");
    facts.values.push_back(makeRuns(udif));
  }

  plist::Value partitions = plist::makeArray();

  if (!addPartitions(udif, partitions, error))
    return false;

  facts.set("Partitions", partitions);
  return true;
}

} // unnamed namespace

bool collect(const std::string &path, bool runs, plist::Value &facts,
             std::string &error) {
  facts = plist::makeDict();

  if (const char *what = getUnsupportedContainer(path)) {
    error = std::string(what) + " are not supported";
    return false;
  }

  platform::FileInfo type;

  if (platform::getFileInfo(path, true, type) &&
      type.type != platform::FILE_REGULAR) {
    error = "The disk image format is not supported by this OS";
    return false;
  }

  archive::FileSource file;
  image::DiskFile disk;

  if (!file.open(path, error) ||
      !image::classifyDiskFile(file, disk, error))
    return false;

  switch (disk) {
  case image::DISK_UDIF:
    return collectUdif(file, runs, facts, error);
  case image::DISK_ENCRYPTED:
    error = "encrypted images are not supported";
    return false;
  case image::DISK_SEGMENT:
    error = "segmented images are not supported";
    return false;
  case image::DISK_SPARSE:
    error = "sparse images are not supported";
    return false;
  case image::DISK_OTHER:
    break;
  }

  return collectRaw(file, facts, error);
}

} // namespace info
