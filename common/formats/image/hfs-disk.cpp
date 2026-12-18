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

#include "common/formats/image/hfs-disk.h"

#include <utility>
#include <vector>

namespace image {

HfsDisk::HfsDisk() {}

HfsDisk::~HfsDisk() {}

HfsDisk::Result HfsDisk::openDisk(const archive::Source &disk,
                                  std::string &error) {
  std::vector<Partition> partitions;

  if (!readPartitions(disk, partitions, error))
    return PARTITION_ERROR;

  std::string reason;

  for (const Partition &partition : partitions) {
    // The volume refers to the slice, so it goes first.
    volumePtr.reset();
    slice.reset(new archive::SliceSource(disk, partition.offset,
                                         partition.size));
    std::unique_ptr<HfsVolume> volume(new HfsVolume);

    if (volume->open(*slice, reason)) {
      volumePtr = std::move(volume);
      chosen = partition;
      return OPENED;
    }
  }

  slice.reset();
  error = reason;
  return NO_VOLUME;
}

HfsDisk::Result HfsDisk::open(const archive::Source &disk,
                              std::string &error) {
  if (isOpen()) {
    error = "the disk is open already";
    return ALREADY_OPEN;
  }

  return openDisk(disk, error);
}

HfsDisk::Result HfsDisk::openFile(const std::string &path, std::string &error,
                                  uint64_t cacheBytes) {
  if (isOpen()) {
    error = "the disk is open already";
    return ALREADY_OPEN;
  }

  file.reset(new archive::FileSource);
  udif.reset(new UdifImage(cacheBytes));

  if (!file->open(path, error) || !udif->open(*file, error)) {
    udif.reset();
    file.reset();
    return SOURCE_ERROR;
  }

  const Result result = openDisk(*udif, error);

  if (result != OPENED) {
    udif.reset();
    file.reset();
  }

  return result;
}

} // namespace image
