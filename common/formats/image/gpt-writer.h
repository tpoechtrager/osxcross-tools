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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_GPT_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_GPT_WRITER_H

// The layout of a disk with one volume, as hdiutil of macOS 27 makes it: a
// GUID partition table (GPTSPUD) with a protective MBR, or no partition map
// (NONE). Apple_Free parts are in front of and behind the volume.

#include <cstdint>
#include <string>

#include "common/formats/image/disk-volume.h"

namespace image {

enum DiskLayout { LAYOUT_GPT, LAYOUT_NONE };

// The GUIDs of a GPT as they are stored (the first three groups
// little-endian), of the disk and of the partition. The version and variant
// bits are set by layOutDisk().
struct GptIds {
  GptIds() {
    for (int i = 0; i < 16; ++i)
      disk[i] = partition[i] = 0;
  }

  uint8_t disk[16];
  uint8_t partition[16];
};

// The sectors that the volume of a disk of 'diskSectors' can have; 0 if it is
// too small for one. Without a partition map the whole disk is the volume,
// with a GPT the largest multiple of 8 sectors that fits.
uint64_t getVolumeSectors(DiskLayout layout, uint64_t diskSectors);

// The parts of the disk. The volume must have the sectors that
// getVolumeSectors() gives for 'diskSectors'; 'diskSectors' 0 makes the
// smallest disk around the volume. 'volume' and its contents must stay valid
// as long as 'disk' is used.
bool layOutDisk(const DiskVolume &volume, DiskLayout layout,
                uint64_t diskSectors, const GptIds &ids, Disk &disk,
                std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_GPT_WRITER_H
