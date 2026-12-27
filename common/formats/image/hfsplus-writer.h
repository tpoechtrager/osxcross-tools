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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_WRITER_H

// A writer for HFS+ volumes (TN1150) from a list of folders, files and
// symbolic links in memory. It does not look at any file system: the data of
// the files comes from archive::Source objects. The volume is not held in
// memory either. It is a Source itself, which reads the trees that were built
// and the sources of the files when a part is asked for. The metadata (names,
// small attributes and the nodes of the trees) is in memory.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/disk-volume.h"
#include "common/formats/image/metadata-limit.h"
#include "common/formats/image/volume-entry.h"

namespace image {

// Names of the shared input types that hdiutil still uses.
typedef VolumeInputType HfsEntryType;
typedef VolumeInputAttribute HfsInputAttribute;
typedef VolumeInputEntry HfsInputEntry;
const HfsEntryType HFS_FOLDER = VOLUME_FOLDER;
const HfsEntryType HFS_FILE = VOLUME_FILE;
const HfsEntryType HFS_SYMLINK = VOLUME_SYMLINK;
const size_t HfsNotLinked = NotLinked;

// Extended attributes up to this size are in the attributes tree, larger ones
// in blocks of their own.
const size_t MaxInlineAttributeSize = 3802;
const size_t MaxHfsEntries = 10000000;

struct HfsVolumeOptions {
  HfsVolumeOptions() : time(0), sectors(0), metadataLimit(MaxVolumeMetadata) {
    for (uint8_t &byte : volumeId)
      byte = 0;
  }

  // Dates of the volume and of what the writer adds, in seconds since 1970.
  int64_t time;
  // The size of the volume in sectors of 512 bytes, or 0 for the smallest
  // one.
  uint64_t sectors;
  uint8_t volumeId[8];
  uint64_t metadataLimit;
};

class HfsPlusWriter : public archive::Source {
public:
  HfsPlusWriter();
  ~HfsPlusWriter();

  // Lays out the volume. The sources of the entries must stay valid. Fails
  // with a message that names the entry it is about.
  bool build(const std::vector<VolumeInputEntry> &entries,
             const HfsVolumeOptions &options, std::string &error);

  // The size in bytes, which is the one that was asked for.
  uint64_t size() const override;

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // The volume for the writers of disks and images.
  DiskVolume getDiskVolume() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_WRITER_H
