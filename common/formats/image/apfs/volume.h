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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_H

// The files and directories of an APFS volume.
//
//   - Names are passed as they are stored, in UTF-8. The entries of a
//     directory come in the order of the bytes of their names.
//   - Hard links have the number of their inode in linkInode. Clones are
//     files of their own.
//   - Data streams with holes, compressed files (decmpfs) and resource forks
//     are read. A file whose content is not in the image (dataless) is
//     listed, but not read.
//   - Of a sealed volume, all data is checked against its hash when it is
//     read, see setVerifyData(). Apple's sealer refuses files with holes; if
//     there is one, it has data without a hash, which is an error.
//
// walk() trusts nothing in the image. It fails for a directory that is not a
// child of the directory that lists it, or is listed twice, so that it cannot
// run in a loop; for names that are not one component of a path; if the type
// of an entry is not that of its inode; and at the limits below. It does not
// check the hashes of the names, the counts of links and entries, or the
// records that a reader does not need (such as the names of hard links in
// the inodes).

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/image/apfs/container.h"
#include "common/formats/image/apfs/file-system.h"
#include "common/formats/image/volume.h"

namespace image {
namespace apfs {

class ApfsVolume : public Volume {
public:
  struct Limits {
    Limits()
        : depth(512), directoryBytes(256u << 20), records(1ull << 30) {}

    // Of directories, the root has 0. A path of PATH_MAX (1024) bytes, the
    // longest that macOS takes, has at most 512 components.
    size_t depth;
    // For the entries of all directories that are open at the same time: that
    // which is listed and those above it.
    size_t directoryBytes;
    // For the attributes, extents and hashes that are read in one walk. Links
    // and clones read those of one stream many times. 64 bytes of an
    // attribute with a data stream count as a record.
    uint64_t records;
  };

  ApfsVolume();

  // Opens 'info', one of the volumes of the container, which must stay valid.
  // Call it once. See FileSystem::open() for the result.
  Result open(Container &container, const VolumeInfo &info, std::string &error);

  const Seal &seal() const { return files.seal(); }

  // Whether walk() puts the hashes of the data of a sealed volume into the
  // entries, so that reading checks them. It is on at the start. The hashes
  // of the tree nodes are always checked.
  void setVerifyData(bool verify) { verifyData = verify; }

  void setLimits(const Limits &newLimits) { limits = newLimits; }

  bool walk(VolumeVisitor &visitor, std::string &error) override;

  bool readFile(const VolumeEntry &entry, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error) const override;

  bool readLink(const VolumeEntry &entry, std::string &target,
                std::string &error) const override;

  bool readResourceFork(const VolumeEntry &entry, uint64_t offset,
                        uint8_t *buffer, size_t size,
                        std::string &error) const override;

private:
  class Walk;

  bool readStoredFork(const VolumeEntry &entry, uint64_t offset,
                      uint8_t *buffer, size_t size, std::string &error) const;

  FileSystem files;
  bool hashedNames;
  bool verifyData;
  Limits limits;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_VOLUME_H
