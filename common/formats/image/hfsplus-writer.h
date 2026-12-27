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

namespace image {

enum HfsEntryType { HFS_FOLDER, HFS_FILE, HFS_SYMLINK };

const size_t HfsNotLinked = static_cast<size_t>(-1);
// Extended attributes up to this size are in the attributes tree, larger ones
// in blocks of their own.
const size_t MaxInlineAttributeSize = 3802;
const size_t MaxHfsEntries = 10000000;
// The most memory for the records of the trees.
const uint64_t MaxHfsMetadata = 1ull << 30;

struct HfsInputAttribute {
  std::string name;
  std::shared_ptr<const archive::Source> value;
};

struct HfsInputEntry {
  HfsInputEntry()
      : parent(0), type(HFS_FOLDER), mode(0), uid(0), gid(0),
        modificationTime(0), hardLinkOf(HfsNotLinked) {}

  // The index of the folder of the entry, which is before it. Entry 0 is the
  // root folder, whose parent is ignored.
  size_t parent;
  // The POSIX name; the one of the root is the name of the volume.
  std::string name;
  HfsEntryType type;
  unsigned mode; // the permission bits, with setuid, setgid and sticky
  uint32_t uid;
  uint32_t gid;
  int64_t modificationTime; // seconds since 1970-01-01
  std::vector<uint8_t> finderInfo; // empty or 32 bytes
  std::vector<HfsInputAttribute> attributes;
  std::string target; // of a symbolic link
  std::shared_ptr<const archive::Source> data;         // of a file, or null
  std::shared_ptr<const archive::Source> resourceFork; // of a file, or null
  // For another name of a file: the index of the first entry of the file. The
  // other fields except parent and name are those of that entry.
  size_t hardLinkOf;
};

struct HfsVolumeOptions {
  HfsVolumeOptions() : time(0), sectors(0), metadataLimit(MaxHfsMetadata) {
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
  bool build(const std::vector<HfsInputEntry> &entries,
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
