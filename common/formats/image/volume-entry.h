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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_ENTRY_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_ENTRY_H

// The folders, files and symbolic links that a volume writer is given. The
// data of the files comes from archive::Source objects.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {

enum VolumeInputType { VOLUME_FOLDER, VOLUME_FILE, VOLUME_SYMLINK };

const size_t NotLinked = static_cast<size_t>(-1);

// A time in nanoseconds since 1970, clamped to what 64 signed bits hold (the
// years 1677 to 2262). 'nanoseconds' is below 1000000000.
inline int64_t getNanosecondTime(int64_t seconds, uint32_t nanoseconds) {
  const int64_t perSecond = 1000000000;

  if (seconds >= INT64_MAX / perSecond)
    return seconds > INT64_MAX / perSecond ||
                   nanoseconds > INT64_MAX % perSecond
               ? INT64_MAX
               : seconds * perSecond + nanoseconds;

  return seconds < INT64_MIN / perSecond ? INT64_MIN
                                         : seconds * perSecond + nanoseconds;
}

struct VolumeInputAttribute {
  std::string name;
  std::shared_ptr<const archive::Source> value;
};

struct VolumeInputEntry {
  VolumeInputEntry()
      : parent(0), type(VOLUME_FOLDER), mode(0), uid(0), gid(0),
        modificationTime(0), modificationNanoseconds(0),
        hardLinkOf(NotLinked) {}

  // The index of the folder of the entry, which is before it. Entry 0 is the
  // root folder, whose parent is ignored.
  size_t parent;
  // The POSIX name; the one of the root is the name of the volume.
  std::string name;
  VolumeInputType type;
  unsigned mode; // the permission bits, with setuid, setgid and sticky
  uint32_t uid;
  uint32_t gid;
  int64_t modificationTime;         // seconds since 1970-01-01
  uint32_t modificationNanoseconds; // of that second; HFS+ drops them
  std::vector<uint8_t> finderInfo;  // empty or 32 bytes
  std::vector<VolumeInputAttribute> attributes;
  std::string target; // of a symbolic link
  std::shared_ptr<const archive::Source> data;         // of a file, or null
  std::shared_ptr<const archive::Source> resourceFork; // of a file, or null
  // For another name of a file: the index of the first entry of the file. The
  // other fields except parent and name are those of that entry.
  size_t hardLinkOf;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_ENTRY_H
