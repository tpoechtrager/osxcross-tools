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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_H

// A reader for HFS+ and HFSX volumes (also inside an HFS wrapper), read only.
// It walks the catalog from the root, depth first, in the order of the
// catalog, and reads the data of files:
//
//   - data forks with the extents of the volume header and the extents
//     overflow file,
//   - symbolic links (the data fork holds the target),
//   - hard links: the entry of a link has the data and attributes of the
//     file in the private directory,
//   - hard links of directories: the link is a directory with the attributes
//     and the entries of the directory "dir_<n>" in a second private
//     directory, so that the same entries are listed under each link. A
//     missing directory, a directory that contains itself and more than
//     MaxLinkedEntries entries below such links make walk() fail. This
//     layout is that of Apple's HFS sources; no volume with such a link was
//     read.
//   - HFS compression (decmpfs): zlib (types 3 and 4), LZVN (types 7 and 8)
//     and LZFSE (types 11 and 12), with the data in the attribute (odd
//     types) or in the resource fork (even types); the entry gives the
//     uncompressed size and the reading returns uncompressed data. LZFSE
//     needs the LZFSE library (see compress/lzfse.h); without it a read of
//     such a file fails. Other types make a read fail.
//
// Names are UTF-8 from the UTF-16 of the volume, as stored (decomposed). A
// '/' in a name on the volume is the ':' of the POSIX name, as the BSD layer
// of macOS shows it. The two private directories of the hard links, directly
// below the root, are not listed.
//
// The threads that can call it are those of volume.h.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/volume.h"

namespace image {

// The most entries that walk() passes from below hard links of directories,
// which can name one directory many times.
const uint64_t MaxLinkedEntries = 1u << 22;

// The entry, extent and visitor of a volume (see volume.h), under the names
// that the users of this reader have.
typedef VolumeExtent HfsExtent;
typedef VolumeEntry HfsEntry;
typedef VolumeVisitor HfsVisitor;

class HfsVolume : public Volume {
public:
  HfsVolume();
  ~HfsVolume();

  // 'partition' is the volume (its offset 0 is the start of the partition)
  // and must stay valid. Fails with a message if it is not HFS+ or HFSX or
  // if the volume header or the trees are invalid.
  bool open(const archive::Source &partition, std::string &error);

  bool walk(VolumeVisitor &visitor, std::string &error) override {
    return walk(visitor, error, MaxLinkedEntries);
  }

  // The same with another limit for the entries below directory hard links.
  bool walk(VolumeVisitor &visitor, std::string &error,
            uint64_t maxLinkedEntries);

  bool readFile(const VolumeEntry &entry, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error) const override;

  bool readLink(const VolumeEntry &entry, std::string &target,
                std::string &error) const override;

  // Only compressed files with data in the resource fork have one here.
  bool readResourceFork(const VolumeEntry &entry, uint64_t offset,
                        uint8_t *buffer, size_t size,
                        std::string &error) const override;

private:
  struct Impl;
  Impl *impl;
};

// A file of a volume as a source of bytes, for the readers of archives. The
// volume must outlive it. The entry is copied.
class HfsFileSource : public archive::Source {
public:
  HfsFileSource(const HfsVolume &volume, const HfsEntry &entry)
      : volume(volume), entry(entry) {}

  uint64_t size() const override { return entry.size; }

  // Fails for a range beyond the end of the file.
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  const HfsVolume &volume;
  HfsEntry entry;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFSPLUS_H
