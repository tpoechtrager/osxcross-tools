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

// 'length' bytes of a source from 'offset', with zeros behind its end.
class PaddedSlice : public archive::Source {
public:
  PaddedSlice(const archive::Source &base, uint64_t offset, uint64_t length)
      : base(base), start(offset), length(length) {}

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (offset > length || size > length - offset) {
      error = "read outside of a part of the disk";
      return false;
    }

    const uint64_t at = start + offset;
    const uint64_t end = base.size();
    const size_t inside =
        at >= end ? 0 : static_cast<size_t>(std::min<uint64_t>(size, end - at));

    if (inside > 0 && !base.read(at, buffer, inside, error))
      return false;

    memset(buffer + inside, 0, size - inside);
    return true;
  }

private:
  const archive::Source &base;
  uint64_t start;
  uint64_t length;
};

const archive::Source &addSlice(Disk &disk, const archive::Source &base,
                                uint64_t offset, uint64_t length) {
  disk.owned.push_back(std::make_shared<PaddedSlice>(base, offset, length));
  return *disk.owned.back();
}

// A part for sectors that no table covers: zeros that the image leaves out.
void addGap(Disk &disk, const archive::Source &base, uint64_t sector,
            uint64_t sectors) {
  DiskPart part;
  const size_t number = disk.parts.size();
  part.name = " (Apple_Free : " + std::to_string(number) + ")";
  part.id = static_cast<int32_t>(number) - 1;
  part.sector = sector;
  part.contents =
      &addSlice(disk, base, base.size(), sectors * SectorBytes);
  const ByteRange range = {0, sectors * SectorBytes};
  part.freeRanges.push_back(range);
  disk.parts.push_back(part);
}

// Whether the GPT at sector 1 and its copy are intact and inside the disk.
bool checkGpt(const archive::Source &file, uint64_t sectors,
              std::string &error) {
  std::vector<uint8_t> header(SectorBytes);
  uint64_t at = 1;
  uint64_t other = 0;

  for (int copy = 0; copy < 2; ++copy) {
    if (!file.read(at * SectorBytes, header.data(), header.size(), error))
      return false;

    const uint32_t size = util::readLE32(&header[12]);
    const uint32_t checksum = util::readLE32(&header[16]);
    util::writeLE32(&header[16], 0);

    if (memcmp(header.data(), "EFI PART", 8) != 0 || size < 92 ||
        size > SectorBytes ||
        compress::crc32(0, header.data(), size) != checksum ||
        util::readLE64(&header[24]) != at) {
      error = copy == 0 ? "damaged partition table"
                        : "damaged or missing copy of the partition table";
      return false;
    }

    other = util::readLE64(&header[32]);

    if (copy == 0 && (other <= 1 || other >= sectors)) {
      error = "the disk is shorter than its partition table says";
      return false;
    }

    at = other;
  }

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

  // The copy of the header, 1024 bytes before the end of the volume.
  uint8_t copy[2];
  std::string error;
  return file.read(bytes - 1024, copy, sizeof(copy), error) &&
         copy[0] == header[0] && copy[1] == header[1];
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

  if (memcmp(head + SectorBytes, "EFI PART", 8) == 0) {
    if (!checkGpt(file, sectors, error))
      return false;

    partitioned = true;
  } else if (scheme == "apm") {
    const uint64_t blockSize = util::readBE16(head + 2);
    const uint64_t blocks = util::readBE32(head + 4);

    if (head[0] == 'E' && head[1] == 'R' && blockSize * blocks > size) {
      error = "the disk is shorter than its partition map says";
      return false;
    }

    partitioned = true;
  } else if (head[510] == 0x55 && head[511] == 0xaa) {
    // readPartitions() leaves entries out that do not fit.
    for (int i = 0; i < 4; ++i) {
      const uint8_t *entry = head + 446 + 16 * i;

      if (entry[4] == 0)
        continue;

      // A protective entry without a GPT, or one that is too long.
      if (entry[4] == 0xee ||
          uint64_t(util::readLE32(entry + 8)) + util::readLE32(entry + 12) >
              sectors) {
        error = "damaged partition table";
        return false;
      }

      partitioned = true;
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

  const std::vector<UdifTable> &tables = image.tables();
  const std::vector<UdifBlock> &blocks = image.blocks();
  std::vector<size_t> order;
  uint64_t total = std::max(udif::getSectorCount(trailer),
                            image.size() / SectorBytes);

  for (size_t i = 0; i < tables.size(); ++i) {
    if (tables[i].sectors == 0)
      continue;

    if (tables[i].sector > MaxSectors || tables[i].sectors > MaxSectors) {
      error = "invalid block table";
      return false;
    }

    order.push_back(i);
    total = std::max(total, tables[i].sector + tables[i].sectors);
  }

  if (total > MaxSectors) {
    error = "invalid number of sectors";
    return false;
  }

  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    return tables[a].sector < tables[b].sector;
  });
  std::vector<std::vector<ByteRange> > free(tables.size());

  for (const UdifBlock &block : blocks) {
    const UdifTable &table = tables[block.table];

    if (block.sector < table.sector ||
        block.sector + block.sectors > table.sector + table.sectors) {
      error = "a block is outside of its block table";
      return false;
    }

    if (block.type == UDIF_IGNORE) {
      const uint64_t begin = (block.sector - table.sector) * SectorBytes;
      const ByteRange range = {begin, begin + block.sectors * SectorBytes};
      free[block.table].push_back(range);
    }
  }

  uint64_t next = 0;

  for (size_t index : order) {
    const UdifTable &table = tables[index];

    if (table.sector < next) {
      error = "overlapping block tables";
      return false;
    }

    if (table.sector > next)
      addGap(disk, image, next, table.sector - next);

    DiskPart part;
    part.name = table.name;
    part.id = table.id;
    part.sector = table.sector;
    part.contents = &addSlice(disk, image, table.sector * SectorBytes,
                              table.sectors * SectorBytes);
    part.freeRanges = free[index];
    disk.parts.push_back(part);
    next = table.sector + table.sectors;
  }

  if (next < total)
    addGap(disk, image, next, total - next);

  if (disk.parts.empty()) {
    error = "the image has no sectors";
    return false;
  }

  disk.sectors = total;
  disk.partitioned = udif::getImageVariant(trailer) == 1;
  return true;
}

bool getRawDisk(const archive::Source &file, bool force, Disk &disk,
                std::string &error) {
  disk = Disk();
  const uint64_t size = file.size();

  if (size == 0 || size % SectorBytes != 0) {
    error = "the size is not a whole number of sectors";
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
