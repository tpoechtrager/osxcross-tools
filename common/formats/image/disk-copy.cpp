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

#include "common/formats/image/disk-copy.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>
#include <vector>

#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/image/apfs/container.h"
#include "common/formats/image/partitions.h"

namespace image {

namespace {

const uint64_t SectorBytes = SectorSize;
// More sectors than any disk that the writers can take, and few enough that
// their bytes can be counted.
const uint64_t MaxSectors = uint64_t(1) << 50;

// 'length' bytes of a source from 'offset'.
class Slice : public archive::Source {
public:
  Slice(const archive::Source &base, uint64_t offset, uint64_t length)
      : base(base), start(offset), length(length) {}

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (offset > length || size > length - offset) {
      error = "read outside of a part of the disk";
      return false;
    }

    return base.read(start + offset, buffer, size, error);
  }

private:
  const archive::Source &base;
  uint64_t start;
  uint64_t length;
};

const archive::Source &addSlice(Disk &disk, const archive::Source &base,
                                uint64_t offset, uint64_t length) {
  disk.owned.push_back(std::make_shared<Slice>(base, offset, length));
  return *disk.owned.back();
}

// Whether all bytes from 'offset' on are zero.
bool isZeroFrom(const archive::Source &file, uint64_t offset, bool &zero,
                std::string &error) {
  std::vector<uint8_t> buffer(1u << 20);
  zero = false;

  while (offset < file.size()) {
    const size_t count = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), file.size() - offset));

    if (!file.read(offset, buffer.data(), count, error))
      return false;

    for (size_t i = 0; i < count; ++i) {
      if (buffer[i] != 0)
        return true;
    }

    offset += count;
  }

  zero = true;
  return true;
}

// Whether the text that ends at 'end' of 'bytes' is the property list of a
// UDIF image, or its beginning. Zeros behind it are left out.
bool endsInList(const std::vector<uint8_t> &bytes, size_t end) {
  static const char Marker[] = "<key>resource-fork</key>";

  while (end > 0 && bytes[end - 1] == 0)
    --end;

  size_t begin = end;

  while (begin > 0 && bytes[begin - 1] != 0)
    --begin;

  const uint8_t *last = bytes.data() + end;
  return std::search(bytes.data() + begin, last, Marker,
                     Marker + sizeof(Marker) - 1) != last;
}

// Whether the end of 'file', which has no trailer where one belongs, shows
// what is left of a UDIF image: a trailer that describes the bytes before it,
// with more data behind it, or a property list of block tables that the file
// ends in. An image inside the file system of a disk is neither.
bool hasUdifRemains(const archive::Source &file, bool &found,
                    std::string &error) {
  // The largest list that is read, and what may come between it and the
  // trailer (a signature).
  const uint64_t maxTail = 64u << 20;
  const uint64_t maxBetween = 64u << 10;
  const size_t count =
      static_cast<size_t>(std::min<uint64_t>(file.size(), maxTail));
  const uint64_t start = file.size() - count;
  std::vector<uint8_t> bytes(count);
  // The version 4 and the size 512 behind the magic "koly", which may be the
  // part that is damaged.
  static const uint8_t Fields[] = {0, 0, 0, 4, 0, 0, 2, 0};
  found = false;

  if (!file.read(start, bytes.data(), bytes.size(), error))
    return false;

  size_t end = bytes.size();

  for (size_t position = 0; position + 4 <= bytes.size(); ++position) {
    const uint8_t *trailer = bytes.data() + position;

    if (bytes.size() - position < udif::TrailerSize) {
      // A trailer that is cut off.
      if (udif::hasMagic(trailer))
        end = std::min(end, position);
    } else if (memcmp(trailer + 4, Fields, sizeof(Fields)) == 0) {
      const uint64_t place = start + position;
      const uint64_t offset = udif::getXmlOffset(trailer);
      const uint64_t length = udif::getXmlLength(trailer);

      if (length != 0 && offset <= place && length <= place - offset &&
          place - offset - length <= maxBetween) {
        found = true;
        return true;
      }
    }
  }

  found = endsInList(bytes, end);
  return true;
}

// One of the two headers of a GPT.
struct GptCopy {
  uint64_t other;
  uint64_t firstUsable;
  uint64_t lastUsable;
  uint8_t guid[16];
  uint32_t entrySize;
  uint64_t entriesLba;
  std::vector<uint8_t> entries;
};

// Reads the header at sector 'at' and its entries, and checks both CRCs.
bool readGptCopy(const archive::Source &file, uint64_t at, GptCopy &copy,
                 bool &valid, std::string &error) {
  const uint64_t sectors = file.size() / SectorBytes;
  uint8_t header[SectorBytes];
  valid = false;

  if (!file.read(at * SectorBytes, header, sizeof(header), error))
    return false;

  const uint32_t size = util::readLE32(header + 12);
  const uint32_t checksum = util::readLE32(header + 16);
  util::writeLE32(header + 16, 0);

  if (memcmp(header, "EFI PART", 8) != 0 || size < 92 || size > SectorBytes ||
      compress::crc32(0, header, size) != checksum ||
      util::readLE64(header + 24) != at)
    return true;

  copy.other = util::readLE64(header + 32);
  copy.firstUsable = util::readLE64(header + 40);
  copy.lastUsable = util::readLE64(header + 48);
  memcpy(copy.guid, header + 56, sizeof(copy.guid));
  const uint64_t lba = util::readLE64(header + 72);
  const uint32_t count = util::readLE32(header + 80);
  copy.entrySize = util::readLE32(header + 84);
  copy.entriesLba = lba;

  // The limits of readPartitions().
  if (count == 0 || count > 4096 || copy.entrySize < 128 ||
      copy.entrySize > 4096 || lba >= sectors)
    return true;

  const uint64_t bytes = uint64_t(count) * copy.entrySize;

  if (bytes > file.size() - lba * SectorBytes)
    return true;

  copy.entries.resize(static_cast<size_t>(bytes));

  if (!file.read(lba * SectorBytes, copy.entries.data(), copy.entries.size(),
                 error))
    return false;

  valid = compress::crc32(0, copy.entries.data(), copy.entries.size()) ==
          util::readLE32(header + 88);
  return true;
}

// Whether the GPT at sector 1 and its copy are intact, say the same and only
// name partitions that are inside the disk. 'end' is the sector behind the
// copy.
bool checkGpt(const archive::Source &file, uint64_t &end, std::string &error) {
  const uint64_t sectors = file.size() / SectorBytes;
  GptCopy primary, backup;
  bool valid = false;

  if (!readGptCopy(file, 1, primary, valid, error))
    return false;

  if (!valid) {
    error = "damaged primary partition table";
    return false;
  }

  if (primary.other <= 1 || primary.other >= sectors) {
    error = "the disk is shorter than its partition table says";
    return false;
  }

  if (!readGptCopy(file, primary.other, backup, valid, error))
    return false;

  if (!valid) {
    error = "damaged or missing backup partition table";
    return false;
  }

  if (backup.other != 1 || backup.firstUsable != primary.firstUsable ||
      backup.lastUsable != primary.lastUsable ||
      memcmp(backup.guid, primary.guid, sizeof(primary.guid)) != 0 ||
      backup.entrySize != primary.entrySize ||
      backup.entries != primary.entries) {
    error = "the primary and the backup partition table differ";
    return false;
  }

  // The primary entries lie between their header and the partitions, those of
  // the copy between the partitions and its header.
  const uint64_t length =
      (primary.entries.size() + SectorBytes - 1) / SectorBytes;

  if (primary.entriesLba < 2 || primary.entriesLba > primary.firstUsable ||
      length > primary.firstUsable - primary.entriesLba ||
      primary.firstUsable > primary.lastUsable ||
      backup.entriesLba <= primary.lastUsable ||
      backup.entriesLba > primary.other ||
      length > primary.other - backup.entriesLba) {
    error = "the partition table entries are in the wrong place";
    return false;
  }

  for (size_t at = 0; at < primary.entries.size(); at += primary.entrySize) {
    const uint8_t *entry = &primary.entries[at];
    static const uint8_t Unused[16] = {0};

    if (memcmp(entry, Unused, sizeof(Unused)) == 0)
      continue;

    const uint64_t first = util::readLE64(entry + 32);
    const uint64_t last = util::readLE64(entry + 40);

    if (first < primary.firstUsable || last < first ||
        last > primary.lastUsable || last >= primary.other) {
      error = "a partition is outside of the disk";
      return false;
    }
  }

  end = primary.other + 1;
  return true;
}

// Whether the HFS+ volume header at byte 1024 describes a volume that fits.
bool isHfsPlus(const archive::Source &file, const uint8_t *header) {
  if (header[0] != 'H' || (header[1] != '+' && header[1] != 'X'))
    return false;

  const uint64_t blockSize = util::readBE32(header + 40);
  const uint64_t blocks = util::readBE32(header + 44);
  const uint64_t bytes = blockSize * blocks;

  if (blockSize < 512 || (blockSize & (blockSize - 1)) != 0 ||
      bytes < 4096 || bytes > file.size())
    return false;

  // The copy of the header is 1024 bytes before the end of the device, which
  // may be a part of a block longer than the volume.
  std::vector<uint64_t> places = {bytes - 1024};

  if (file.size() - bytes < blockSize)
    places.push_back(file.size() - 1024);

  for (uint64_t place : places) {
    uint8_t copy[2];
    std::string error;

    if (file.read(place, copy, sizeof(copy), error) && copy[0] == header[0] &&
        copy[1] == header[1])
      return true;
  }

  return false;
}

// A part of a partitioned raw disk that gets a block table of its own.
struct Region {
  uint64_t begin; // in sectors
  uint64_t end;
  std::string name; // of the table, without the number
};

// The name that the tables of Apple's images have for a partition.
std::string getPartitionName(const Partition &partition) {
  if (partition.scheme == "gpt") {
    if (partition.type == "48465300-0000-11aa-aa11-00306543ecac")
      return partition.name + " (Apple_HFS";

    if (partition.type == "7c3457ef-0000-11aa-aa11-00306543ecac")
      return partition.name + " (Apple_APFS";
  }

  return partition.name + " (" + partition.type;
}

// The table of the GPT whose header is at 'at', and the header.
bool addGptRegions(const archive::Source &file, uint64_t at, bool primary,
                   std::vector<Region> &regions, uint64_t &other,
                   std::string &error) {
  uint8_t header[SectorBytes];

  if (!file.read(at * SectorBytes, header, sizeof(header), error))
    return false;

  other = util::readLE64(header + 32);
  const uint64_t entries = util::readLE64(header + 72);
  const uint64_t bytes = uint64_t(util::readLE32(header + 80)) *
                         util::readLE32(header + 84);
  const std::string which = primary ? "Primary" : "Backup";
  regions.push_back(
      {at, at + 1, "GPT Header (" + which + " GPT Header"});

  if (entries < file.size() / SectorBytes && bytes <= file.size())
    regions.push_back({entries, entries + (bytes + SectorBytes - 1) /
                                              SectorBytes,
                       "GPT Partition Data (" + which + " GPT Table"});

  return true;
}

// Cuts the disk at the ends of the partitions and of what describes them.
// Sectors between them are parts of their own.
bool addPartitionedParts(Disk &disk, const archive::Source &file,
                         std::string &error) {
  std::vector<Partition> partitions;

  if (!readPartitions(file, partitions, error))
    return false;

  const uint64_t sectors = file.size() / SectorBytes;
  std::vector<Region> regions;

  if (partitions[0].scheme == "gpt") {
    uint64_t other = 0;
    uint64_t unused = 0;
    regions.push_back({0, 1, "Protective Master Boot Record (MBR"});

    if (!addGptRegions(file, 1, true, regions, other, error) ||
        !addGptRegions(file, other, false, regions, unused, error))
      return false;
  } else {
    // The Apple partition map is one of its partitions.
    regions.push_back({0, 1, partitions[0].scheme == "apm"
                                 ? "Driver Descriptor Map (DDM"
                                 : "Master Boot Record (MBR"});
  }

  for (const Partition &partition : partitions) {
    if (partition.scheme != "none")
      regions.push_back({partition.offset / SectorBytes,
                         (partition.offset + partition.size) / SectorBytes,
                         getPartitionName(partition)});
  }

  std::vector<uint64_t> cuts = {0, sectors};

  for (Region &region : regions) {
    region.end = std::min(region.end, sectors);

    if (region.begin < region.end) {
      cuts.push_back(region.begin);
      cuts.push_back(region.end);
    }
  }

  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

  for (size_t i = 0; i + 1 < cuts.size(); ++i) {
    std::string name = " (Apple_Free";

    for (const Region &region : regions) {
      if (region.begin <= cuts[i] && cuts[i] < region.end) {
        name = region.name;
        break;
      }
    }

    DiskPart part;
    const size_t number = disk.parts.size();
    part.name = name + " : " + std::to_string(number) + ")";
    part.id = static_cast<int32_t>(number) - 1;
    part.sector = cuts[i];
    part.contents = &addSlice(disk, file, cuts[i] * SectorBytes,
                              (cuts[i + 1] - cuts[i]) * SectorBytes);
    disk.parts.push_back(part);
  }

  return true;
}

// The type in the name of the block table of a raw disk without a partition
// map, or whether there is one. Fails for a disk that is not recognized.
bool recognizeDisk(const archive::Source &file, std::string &type,
                   bool &partitioned, std::string &error) {
  const uint64_t size = file.size();
  const uint64_t sectors = size / SectorBytes;
  type.clear();
  partitioned = false;

  if (size < 4096) {
    error = "too small for a disk";
    return false;
  }

  uint8_t head[2048];

  if (!file.read(0, head, sizeof(head), error))
    return false;

  std::vector<Partition> partitions;

  if (!readPartitions(file, partitions, error))
    return false;

  const std::string &scheme = partitions[0].scheme;
  // The sector behind what the partition map describes.
  uint64_t end = 0;

  if (memcmp(head + SectorBytes, "EFI PART", 8) == 0) {
    if (!checkGpt(file, end, error))
      return false;

    // The copy has to end the disk, so padding would make a wrong one.
    if (end != sectors) {
      error = "the file goes on behind the copy of the partition table";
      return false;
    }

    partitioned = true;
  } else {
    // A copy of a GPT without the primary one.
    GptCopy backup;
    bool valid = false;

    if (!readGptCopy(file, sectors - 1, backup, valid, error))
      return false;

    if (valid && backup.other == 1) {
      error = "damaged primary partition table";
      return false;
    }
  }

  if (!partitioned && scheme == "apm") {
    const uint64_t blockSize = util::readBE16(head + 2);
    const uint64_t blocks = util::readBE32(head + 4);
    const bool described = head[0] == 'E' && head[1] == 'R';

    if (described && blockSize * blocks > size) {
      error = "the disk is shorter than its partition map says";
      return false;
    }

    // readPartitions() leaves entries out that do not fit.
    uint8_t first[8];
    const uint64_t entry = described && blockSize >= 512 ? blockSize : 512;

    if (!file.read(entry, first, sizeof(first), error))
      return false;

    if (util::readBE32(first + 4) != partitions.size()) {
      error = "damaged partition table";
      return false;
    }

    for (const Partition &partition : partitions)
      end = std::max(end, (partition.offset + partition.size) / SectorBytes);

    if (described)
      end = std::max(end, blockSize * blocks / SectorBytes);

    partitioned = true;
  } else if (!partitioned && head[510] == 0x55 && head[511] == 0xaa) {
    // readPartitions() leaves entries out that do not fit.
    for (int i = 0; i < 4; ++i) {
      const uint8_t *entry = head + 446 + 16 * i;

      if (entry[4] == 0)
        continue;

      const uint64_t behind =
          uint64_t(util::readLE32(entry + 8)) + util::readLE32(entry + 12);

      // A protective entry without a GPT, or one that is too long.
      if (entry[4] == 0xee || behind > sectors) {
        error = "damaged partition table";
        return false;
      }

      end = std::max(end, behind);
      partitioned = true;
    }
  }

  if (partitioned) {
    bool zero = false;

    if (!isZeroFrom(file, end * SectorBytes, zero, error))
      return false;

    if (!zero) {
      error = "data follows the end of the partitioned disk";
      return false;
    }
  }

  if (partitioned)
    return true;

  if (isHfsPlus(file, head + 1024)) {
    type = "Apple_HFS";
    return true;
  }

  if (memcmp(head + 32, "NXSB", 4) == 0) {
    apfs::Container container;

    if (container.open(file, error) == apfs::OPENED) {
      type = "Apple_APFS";
      return true;
    }

    error = "damaged APFS container: " + error;
    return false;
  }

  error = "no partition map, HFS+ volume or APFS container";
  return false;
}

} // unnamed namespace

bool classifyDiskFile(const archive::Source &file, DiskFile &type,
                      std::string &error) {
  const uint64_t size = file.size();
  uint8_t first[8] = {0};
  uint8_t last[udif::TrailerSize] = {0};
  type = DISK_OTHER;

  if (size >= sizeof(first) && !file.read(0, first, sizeof(first), error))
    return false;

  if (size >= sizeof(last) &&
      !file.read(size - sizeof(last), last, sizeof(last), error))
    return false;

  // Version 2 has its header in front, version 1 at the end.
  if (memcmp(first, "encrcdsa", 8) == 0 ||
      memcmp(last + sizeof(last) - 8, "cdsaencr", 8) == 0)
    type = DISK_ENCRYPTED;
  else if (memcmp(first, "sprs", 4) == 0)
    type = DISK_SPARSE;
  else if (size >= sizeof(last) && udif::hasMagic(last))
    type = udif::getSegmentCount(last) > 1 || udif::getSegmentNumber(last) > 1
               ? DISK_SEGMENT
               : DISK_UDIF;

  return true;
}

bool getUdifDisk(const archive::Source &file, const UdifImage &image,
                 Disk &disk, std::string &error) {
  disk = Disk();
  uint8_t trailer[udif::TrailerSize];

  if (!file.read(file.size() - sizeof(trailer), trailer, sizeof(trailer),
                 error))
    return false;

  if (udif::getSegmentCount(trailer) > 1 ||
      udif::getSegmentNumber(trailer) > 1) {
    error = "segmented images are not supported";
    return false;
  }

  const std::vector<UdifTable> &tables = image.tables();
  const std::vector<UdifBlock> &blocks = image.blocks();
  std::vector<size_t> order;

  for (size_t i = 0; i < tables.size(); ++i) {
    if (tables[i].sectors == 0)
      continue;

    if (tables[i].sector > MaxSectors || tables[i].sectors > MaxSectors) {
      error = "invalid block table";
      return false;
    }

    order.push_back(i);
  }

  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    return tables[a].sector < tables[b].sector;
  });
  std::vector<std::vector<ByteRange> > free(tables.size());
  // The sectors of each table that have a block.
  std::vector<uint64_t> described(tables.size(), 0);

  for (const UdifBlock &block : blocks) {
    const UdifTable &table = tables[block.table];

    if (block.sector < table.sector ||
        block.sector + block.sectors > table.sector + table.sectors) {
      error = "a block is outside of its block table";
      return false;
    }

    // The reader refuses blocks that overlap.
    described[block.table] += block.sectors;

    if (block.type == UDIF_IGNORE) {
      const uint64_t begin = (block.sector - table.sector) * SectorBytes;
      const ByteRange range = {begin, begin + block.sectors * SectorBytes};
      free[block.table].push_back(range);
    }
  }

  uint64_t next = 0;
  std::set<int32_t> ids;
  bool unique = true;

  for (size_t index : order) {
    const UdifTable &table = tables[index];

    if (table.sector < next) {
      error = "overlapping block tables";
      return false;
    }

    if (table.sector > next) {
      error = "sectors that no block table covers";
      return false;
    }

    if (described[index] != table.sectors) {
      error = "a block table does not describe all of its sectors";
      return false;
    }

    DiskPart part;
    part.name = table.name;
    part.id = table.id;
    part.sector = table.sector;
    part.contents = &addSlice(disk, image, table.sector * SectorBytes,
                              table.sectors * SectorBytes);
    part.freeRanges = free[index];
    disk.parts.push_back(part);
    unique = ids.insert(table.id).second && unique;
    next = table.sector + table.sectors;
  }

  if (disk.parts.empty()) {
    error = "the image has no sectors";
    return false;
  }

  if (udif::getSectorCount(trailer) != next) {
    error = "the number of sectors does not match the block tables";
    return false;
  }

  disk.sectors = next;
  disk.partitioned = udif::getImageVariant(trailer) == 1;

  // macOS finds a table by its number, so each needs its own. A partitioned
  // disk counts from -1, as gpt-writer does.
  if (!unique) {
    int32_t id = disk.partitioned ? -1 : 0;

    for (DiskPart &part : disk.parts)
      part.id = id++;
  }

  return true;
}

bool getRawDisk(const archive::Source &file, bool force, Disk &disk,
                std::string &error, bool *damagedImage) {
  disk = Disk();

  if (damagedImage)
    *damagedImage = false;

  const uint64_t size = file.size();

  if (size == 0 || size % SectorBytes != 0) {
    error = "the size is not a whole number of sectors";
    return false;
  }

  bool remains = false;

  if (!hasUdifRemains(file, remains, error))
    return false;

  if (remains) {
    if (damagedImage)
      *damagedImage = true;

    error = "it looks like a damaged UDIF image";
    return false;
  }

  std::string type;
  bool partitioned = false;

  if (!recognizeDisk(file, type, partitioned, error)) {
    if (!force)
      return false;

    type = "unknown partition";
    partitioned = false;
    error.clear();
  }

  disk.sectors = size / SectorBytes;
  disk.partitioned = partitioned;

  if (partitioned)
    return addPartitionedParts(disk, file, error);

  DiskPart part;
  part.name = "whole disk (" + type + " : 0)";
  part.id = 0;
  part.sector = 0;
  part.contents = &addSlice(disk, file, 0, size);
  disk.parts.push_back(part);
  return true;
}

} // namespace image
