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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_DISK_VOLUME_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_DISK_VOLUME_H

// A file system and a disk as the writers of disks and disk images see them
// (gpt-writer.h and udif-writer.h), which know nothing about the file system.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {

// The bytes from 'begin' up to 'end'.
struct ByteRange {
  uint64_t begin;
  uint64_t end;
};

struct DiskVolume {
  // The volume, a whole number of sectors.
  const archive::Source *contents;
  // The type of the GPT partition, as in the GUID of the specification.
  std::string partitionType;
  // The type in the name of the UDIF block table, such as "Apple_HFS".
  std::string udifType;
  // The parts that the file system does not use, in order. Disk images may
  // leave them out.
  std::vector<ByteRange> freeRanges;
};

// A part of a disk, which an image keeps in a block table of its own.
struct DiskPart {
  DiskPart() : id(0), sector(0), contents(nullptr) {}

  std::string name; // of the block table
  int32_t id;
  uint64_t sector; // the first sector on the disk
  // A whole number of sectors.
  const archive::Source *contents;
  // Bytes of the contents that are not used.
  std::vector<ByteRange> freeRanges;
};

struct Disk {
  Disk() : sectors(0), partitioned(false) {}

  std::vector<DiskPart> parts; // in the order of the disk
  uint64_t sectors;
  bool partitioned;
  // The sources of parts that are not those of the volume.
  std::vector<std::shared_ptr<archive::Source> > owned;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_DISK_VOLUME_H
