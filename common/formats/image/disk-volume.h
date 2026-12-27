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

// A file system as the writers of disks and disk images see it (gpt-writer.h
// and udif-writer.h), which know nothing about the file system.

#include <cstdint>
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

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_DISK_VOLUME_H
