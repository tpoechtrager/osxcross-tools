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

#include "common/formats/image/gpt-writer.h"

#include <cstring>

#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"

namespace image {

namespace {

const uint64_t SectorBytes = 512;
// The sectors of the protective MBR, the header and the entries in front of
// the first usable sector (34), then an Apple_Free part up to the volume.
const uint64_t FirstUsable = 34;
const uint64_t VolumeStart = 40;
const uint64_t EntrySectors = 32;
// Behind the volume: the free sectors that hdiutil adds by default, and the
// copies of the entries and of the header.
const uint64_t DefaultFreeEnd = 3;
const uint64_t EndSectors = EntrySectors + 1;
const size_t EntrySize = 128;
const size_t EntryCount = EntrySectors * SectorBytes / EntrySize;
const size_t HeaderSize = 92;

typedef std::vector<uint8_t> Bytes;

class OwnedSource : public archive::Source {
public:
  explicit OwnedSource(const Bytes &bytes) : bytes(bytes) {}

  uint64_t size() const override { return bytes.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &) const override {
    memcpy(buffer, bytes.data() + offset, count);
    return true;
  }

private:
  Bytes bytes;
};

// The 16 stored bytes of "48465300-0000-11aa-aa11-00306543ecac".
bool parseGuid(const std::string &text, uint8_t *out) {
  util::Bytes bytes;
  std::string digits;

  for (char c : text) {
    if (c != '-')
      digits += c;
  }

  if (!util::fromHex(digits, bytes) || bytes.size() != 16)
    return false;

  const int order[16] = {3, 2,  1,  0,  5,  4,  7,  6,
                         8, 9, 10, 11, 12, 13, 14, 15};

  for (int i = 0; i < 16; ++i)
    out[i] = bytes[order[i]];

  return true;
}

// Version 4 (random) and the variant of RFC 4122, in the stored form.
void markRandom(uint8_t *guid) {
  guid[7] = static_cast<uint8_t>((guid[7] & 0x0f) | 0x40);
  guid[8] = static_cast<uint8_t>((guid[8] & 0x3f) | 0x80);
}

Bytes makeProtectiveMbr(uint64_t sectors) {
  Bytes mbr(SectorBytes, 0);
  uint8_t *entry = &mbr[446];
  const uint8_t chs[3] = {0xfe, 0xff, 0xff};
  memcpy(entry + 1, chs, 3);
  entry[4] = 0xee;
  memcpy(entry + 5, chs, 3);
  util::writeLE32(entry + 8, 1);
  util::writeLE32(entry + 12, sectors - 1 > UINT32_MAX
                                  ? UINT32_MAX
                                  : static_cast<uint32_t>(sectors - 1));
  mbr[510] = 0x55;
  mbr[511] = 0xaa;
  return mbr;
}

// The header at sector 'self', whose copy is at 'other' and whose entries
// start at 'entriesAt'.
Bytes makeHeader(uint64_t self, uint64_t other, uint64_t entriesAt,
                 uint64_t sectors, const uint8_t *diskGuid,
                 const Bytes &entries) {
  Bytes header(SectorBytes, 0);
  memcpy(&header[0], "EFI PART", 8);
  util::writeLE32(&header[8], 0x10000); // revision 1.0
  util::writeLE32(&header[12], HeaderSize);
  util::writeLE64(&header[24], self);
  util::writeLE64(&header[32], other);
  util::writeLE64(&header[40], FirstUsable);
  util::writeLE64(&header[48], sectors - FirstUsable);
  memcpy(&header[56], diskGuid, 16);
  util::writeLE64(&header[72], entriesAt);
  util::writeLE32(&header[80], EntryCount);
  util::writeLE32(&header[84], EntrySize);
  util::writeLE32(&header[88],
                  compress::crc32(0, entries.data(), entries.size()));
  util::writeLE32(&header[16], compress::crc32(0, header.data(), HeaderSize));
  return header;
}

void addPart(Disk &disk, const std::string &name, uint64_t sector,
             const archive::Source &contents) {
  DiskPart part;
  const int number = static_cast<int>(disk.parts.size());
  part.name = name + std::to_string(number) + ")";
  part.id = number - 1;
  part.sector = sector;
  part.contents = &contents;
  disk.parts.push_back(part);
}

const archive::Source &own(Disk &disk, const Bytes &bytes) {
  disk.owned.push_back(std::make_shared<OwnedSource>(bytes));
  return *disk.owned.back();
}

// An Apple_Free part, which the image leaves out.
void addFree(Disk &disk, uint64_t sector, uint64_t sectors) {
  if (sectors == 0)
    return;

  addPart(disk, " (Apple_Free : ", sector,
          own(disk, Bytes(static_cast<size_t>(sectors * SectorBytes), 0)));
  const ByteRange range = {0, sectors * SectorBytes};
  disk.parts.back().freeRanges.push_back(range);
}

} // unnamed namespace

uint64_t getVolumeSectors(DiskLayout layout, uint64_t diskSectors) {
  if (layout == LAYOUT_NONE)
    return diskSectors;

  if (diskSectors < VolumeStart + EndSectors)
    return 0;

  return (diskSectors - VolumeStart - EndSectors) / 8 * 8;
}

bool layOutDisk(const DiskVolume &volume, DiskLayout layout,
                uint64_t diskSectors, const GptIds &ids, Disk &disk,
                std::string &error) {
  disk = Disk();
  const uint64_t bytes = volume.contents->size();

  if (bytes % SectorBytes != 0) {
    error = "the volume is not a whole number of sectors";
    return false;
  }

  const uint64_t volumeSectors = bytes / SectorBytes;

  if (layout == LAYOUT_NONE) {
    disk.sectors = volumeSectors;
    addPart(disk, "whole disk (" + volume.udifType + " : ", 0,
            *volume.contents);
    disk.parts.back().id = 0;
    disk.parts.back().freeRanges = volume.freeRanges;
    return true;
  }

  disk.partitioned = true;
  disk.sectors = diskSectors != 0 ? diskSectors
                                  : VolumeStart + volumeSectors +
                                        DefaultFreeEnd + EndSectors;

  if (volumeSectors == 0 ||
      (diskSectors != 0 &&
       getVolumeSectors(layout, diskSectors) != volumeSectors)) {
    error = "the volume does not fit the disk";
    return false;
  }

  GptIds guids = ids;
  markRandom(guids.disk);
  markRandom(guids.partition);

  Bytes entries(EntryCount * EntrySize, 0);

  if (!parseGuid(volume.partitionType, &entries[0])) {
    error = "invalid partition type";
    return false;
  }

  memcpy(&entries[16], guids.partition, 16);
  util::writeLE64(&entries[32], VolumeStart);
  util::writeLE64(&entries[40], VolumeStart + volumeSectors - 1);
  const std::string label = "disk image";

  for (size_t i = 0; i < label.size(); ++i)
    entries[56 + 2 * i] = static_cast<uint8_t>(label[i]);

  const uint64_t last = disk.sectors - 1;
  const uint64_t backupEntries = last - EntrySectors;
  addPart(disk, "Protective Master Boot Record (MBR : ", 0,
          own(disk, makeProtectiveMbr(disk.sectors)));
  addPart(disk, "GPT Header (Primary GPT Header : ", 1,
          own(disk, makeHeader(1, last, 2, disk.sectors, guids.disk,
                               entries)));
  addPart(disk, "GPT Partition Data (Primary GPT Table : ", 2,
          own(disk, entries));
  addFree(disk, FirstUsable, VolumeStart - FirstUsable);
  addPart(disk, "disk image (" + volume.udifType + " : ", VolumeStart,
          *volume.contents);
  disk.parts.back().freeRanges = volume.freeRanges;
  addFree(disk, VolumeStart + volumeSectors,
          backupEntries - VolumeStart - volumeSectors);
  addPart(disk, "GPT Partition Data (Backup GPT Table : ", backupEntries,
          own(disk, entries));
  addPart(disk, "GPT Header (Backup GPT Header : ", last,
          own(disk, makeHeader(last, 1, backupEntries, disk.sectors,
                               guids.disk, entries)));
  return true;
}

} // namespace image
