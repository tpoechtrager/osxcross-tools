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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_PARTITIONS_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_PARTITIONS_H

// The partition table of a disk: an Apple partition map (the images of
// Xcode 2 to 6), a GUID partition table (Xcode 7.3.1; a protective MBR in
// front of it is skipped), an MBR, or none, in which case the whole disk is
// one partition.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {

struct Partition {
  Partition() : offset(0), size(0) {}

  // "apm", "gpt", "mbr" or "none".
  std::string scheme;
  // APM: the type string (Apple_HFS); GPT: the type GUID in lower case
  // (48465300-0000-11aa-aa11-00306543ecac for HFS+); MBR: the type byte as
  // "0xaf".
  std::string type;
  std::string name;
  uint64_t offset; // in bytes
  uint64_t size;
};

// Reads the table at the start of 'disk'. Entries that are empty or outside
// the disk are left out. Fails only if the disk cannot be read. A table that
// is damaged is not an error, as then the disk may still hold a file system
// at its start: the result is the whole disk as "none".
//
// The hybrid discs of "UNIVERSAL CD" have two Apple partition maps: in blocks
// of 2048 bytes as the driver descriptor says, and in blocks of 512 bytes.
// 'smallApmBlocks' takes the second one if there is one, as diskutil does.
bool readPartitions(const archive::Source &disk,
                    std::vector<Partition> &partitions, std::string &error,
                    bool smallApmBlocks = false);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_PARTITIONS_H
