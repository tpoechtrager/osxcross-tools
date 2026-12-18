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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFS_DISK_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFS_DISK_H

// The HFS+ or HFSX volume of a disk: reads the partition table and opens the
// first partition that holds such a volume.
//
// The disk owns the chosen partition (a slice of the disk) and the volume.
// The lifetimes nest: the source of the disk outlives the HfsDisk, the
// HfsDisk outlives every HfsFileSource and visitor that uses its volume.
// Inside, the volume is destroyed before the slice, the slice before the
// image and the file that openFile() opened.

#include <cstdint>
#include <memory>
#include <string>

#include "common/formats/archive/file-source.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"

namespace image {

class HfsDisk {
public:
  enum Result {
    OPENED,
    // open() or openFile() was called on a disk that is open already.
    ALREADY_OPEN,
    // openFile(): the file or the UDIF image in it cannot be opened.
    SOURCE_ERROR,
    // The partition table cannot be read. A damaged table is not this
    // error (see readPartitions()).
    PARTITION_ERROR,
    // No partition holds an HFS+ or HFSX volume.
    NO_VOLUME
  };

  HfsDisk();
  ~HfsDisk();

  // A disk is neither copied nor moved: its slice and its volume refer to
  // members of it.
  HfsDisk(const HfsDisk &) = delete;
  HfsDisk &operator=(const HfsDisk &) = delete;

  // Opens the volume of a disk that is already open (a UdifImage or another
  // source), which must outlive this object. Tries the partitions in the
  // order of the table and keeps the first with a volume. 'error' is the
  // message of the failed step: of readPartitions() for PARTITION_ERROR, and
  // for NO_VOLUME the message of the volume of the last partition, empty if
  // the table has none. A disk that is not opened stays empty, and open() can
  // be called again.
  Result open(const archive::Source &disk, std::string &error);

  // Opens the file as a UDIF image and then its volume as open() does. The
  // disk owns the file and the image. 'cacheBytes' is the cache of the image
  // (see UdifImage).
  Result openFile(const std::string &path, std::string &error,
                  uint64_t cacheBytes = 32u << 20);

  // The accessors below need an open disk.
  bool isOpen() const { return volumePtr.get() != nullptr; }
  HfsVolume &volume() { return *volumePtr; }
  const HfsVolume &volume() const { return *volumePtr; }

  // The partition of the volume, and its bytes (offset 0 is the start of the
  // partition, as for the volume).
  const Partition &partition() const { return chosen; }
  const archive::Source &partitionSource() const { return *slice; }

private:
  Result openDisk(const archive::Source &disk, std::string &error);

  // In the order of their lifetimes, the last is destroyed first.
  std::unique_ptr<archive::FileSource> file;
  std::unique_ptr<UdifImage> udif;
  std::unique_ptr<archive::SliceSource> slice;
  std::unique_ptr<HfsVolume> volumePtr;
  Partition chosen;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFS_DISK_H
