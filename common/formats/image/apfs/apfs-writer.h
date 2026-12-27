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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_APFS_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_APFS_WRITER_H

// A writer for APFS containers with one volume, from the same entries as
// HfsPlusWriter takes (hfsplus-writer.h). The container is written once, with
// one checkpoint. It is not held in memory: it is a Source, which has the
// metadata and reads the sources of the files when a part is asked for.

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

struct ApfsVolumeOptions {
  ApfsVolumeOptions()
      : time(0), sectors(0), caseSensitive(false),
        metadataLimit(MaxVolumeMetadata) {
    for (int i = 0; i < 16; ++i)
      containerUuid[i] = volumeUuid[i] = 0;
  }

  // Of the volume and of what the writer adds, in seconds since 1970.
  int64_t time;
  // The size in sectors of 512 bytes, or 0 for one with free space: a tenth of
  // what is used, at least 10 MiB, rounded up to 1 MiB. The container is a
  // whole number of blocks of 4096 bytes, the sectors behind it are zero.
  uint64_t sectors;
  bool caseSensitive;
  // The writer sets the version and variant bits.
  uint8_t containerUuid[16];
  uint8_t volumeUuid[16];
  uint64_t metadataLimit;
};

class ApfsWriter : public archive::Source {
public:
  ApfsWriter();
  ~ApfsWriter();

  // Lays out the container. The sources of the entries must stay valid. The
  // name of entry 0 is that of the volume. Fails with a message that names the
  // entry it is about.
  bool build(const std::vector<VolumeInputEntry> &entries,
             const ApfsVolumeOptions &options, std::string &error);

  uint64_t size() const override;

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // The container for the writers of disks and images.
  DiskVolume getDiskVolume() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_APFS_WRITER_H
