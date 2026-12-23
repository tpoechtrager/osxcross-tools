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
// walk() uses the B-tree caches and must not run twice at the same time.
// readFile() and readLink() only read from the disk and can be called by
// several threads at once.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"

namespace image {

// The most entries that walk() passes from below hard links of directories,
// which can name one directory many times.
const uint64_t MaxLinkedEntries = 1u << 22;

struct HfsExtent {
  uint32_t start; // in allocation blocks
  uint32_t count;
};

struct HfsEntry {
  enum Type { FILE, DIRECTORY, SYMLINK, OTHER };

  // How the content of a file is stored.
  enum Storage {
    PLAIN,           // the data fork
    COMPRESSED_ATTR, // decmpfs type 3, 7 or 11: the data in the attribute
    COMPRESSED_RSRC, // decmpfs type 4, 8 or 12: blocks in the resource fork
    UNSUPPORTED      // another decmpfs type: 'compression' has it
  };

  HfsEntry()
      : type(FILE), mode(0), uid(0), gid(0), mtime(0), size(0), fileId(0),
        hasPermissions(false), linkInode(0), storage(PLAIN), compression(0),
        forkSize(0), rsrcSize(0) {}

  // The path from the root of the volume, without the name of the volume and
  // without a leading '/'.
  std::string path;
  Type type;
  // The permissions and the file type bits of st_mode. If the volume has no
  // permissions for the entry, the defaults 0755 for directories and
  // 0644 for files, and hasPermissions is false.
  uint32_t mode;
  uint32_t uid;
  uint32_t gid;
  int64_t mtime; // Unix time
  // The size of the content (uncompressed for compressed files); 0 for
  // directories.
  uint64_t size;
  uint32_t fileId;
  bool hasPermissions;
  // The number of the inode if the entry is a hard link (of a file or a
  // directory), else 0.
  uint32_t linkInode;

  Storage storage;
  uint32_t compression; // the decmpfs type, 0 if none
  std::vector<HfsExtent> extents; // of the data fork (or resource fork)
  uint64_t forkSize;              // the logical size of that fork
  std::vector<uint8_t> inlineData; // the attribute of COMPRESSED_ATTR
  std::vector<HfsExtent> rsrcExtents;
  uint64_t rsrcSize;
};

class HfsVisitor {
public:
  enum Action {
    CONTINUE,
    SKIP, // for a directory: do not list what is in it
    STOP  // end the walk; walk() succeeds
  };

  virtual ~HfsVisitor() {}

  // A directory is passed before its entries. The entry is valid during the
  // call only.
  virtual Action entry(const HfsEntry &entry) = 0;
};

class HfsVolume {
public:
  HfsVolume();
  ~HfsVolume();

  HfsVolume(const HfsVolume &) = delete;
  HfsVolume &operator=(const HfsVolume &) = delete;

  // 'partition' is the volume (its offset 0 is the start of the partition)
  // and must stay valid. Fails with a message if it is not HFS+ or HFSX or
  // if the volume header or the trees are invalid.
  bool open(const archive::Source &partition, std::string &error);

  bool isCaseSensitive() const { return caseSensitive; }
  uint32_t blockSize() const { return allocationSize; }

  // The name of the volume, which is the name of the root directory.
  const std::string &volumeName() const { return name; }

  // Calls the visitor for every entry below the root. Fails if the catalog
  // is damaged; the entries that were passed before stay passed.
  bool walk(HfsVisitor &visitor, std::string &error,
            uint64_t maxLinkedEntries = MaxLinkedEntries);

  // Reads 'size' bytes of the content from 'offset'; the range must be inside
  // the size of the entry.
  bool readFile(const HfsEntry &entry, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error) const;

  // The target of a symbolic link.
  bool readLink(const HfsEntry &entry, std::string &target,
                std::string &error) const;

private:
  struct Impl;
  Impl *impl;

  bool caseSensitive;
  uint32_t allocationSize;
  std::string name;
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
