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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_H

// A file system volume that is read only: the entries that walk() passes and
// the reading of their content.
//
// Threads: walk() reads the trees of the file system, keeps caches and must
// not run twice at the same time. It resolves where the data of a file is and
// puts that into the entry. readFile(), readLink() and readResourceFork()
// take everything from the entry, never touch a tree and can be called by
// several threads at once, also while walk() runs.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/crypto/crypto.h"

namespace image {

// The most extents that one fork of an entry can have, so that an entry can
// be copied and kept; walk() fails above it.
const size_t MaxEntryExtents = 1u << 20;

// The most hashes that one fork of an entry can have.
const size_t MaxEntryHashes = 1u << 22;

// A run of allocation blocks of the volume. The extents of a fork are in the
// order of its bytes. On an APFS volume, a run that starts at block 0 is a
// hole and reads as zeros; on an HFS+ volume block 0 is a block like others.
struct VolumeExtent {
  uint64_t start; // in blocks of Volume::blockSize()
  uint64_t count;
};

// The hashes of the content of a fork, which a sealed APFS volume has. If
// 'algorithm' is known, reading fails for bytes that differ from their hash
// and for bytes that have none.
struct DataHashes {
  // Bytes of the content. The last range goes on to the end of a block.
  struct Range {
    uint64_t start;
    uint64_t size;
  };

  DataHashes() : algorithm(crypto::UNKNOWN_HASH_ALGORITHM) {}

  bool present() const { return algorithm != crypto::UNKNOWN_HASH_ALGORITHM; }

  crypto::HashAlgorithm algorithm;
  std::vector<Range> ranges;    // in the order of the content, no overlap
  std::vector<uint8_t> digests; // one for each range, without space between
};

struct VolumeEntry {
  enum Type { FILE, DIRECTORY, SYMLINK, OTHER };

  // How the content of a file is stored.
  enum Storage {
    PLAIN,           // the data fork
    COMPRESSED_ATTR, // decmpfs type 3, 7, 9 or 11: data in the attribute
    COMPRESSED_RSRC, // decmpfs type 4, 8, 10 or 12: resource fork blocks
    UNSUPPORTED      // another decmpfs type: 'compression' has it
  };

  VolumeEntry()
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
  uint64_t fileId; // the number of the inode (the catalog node ID of HFS+)
  bool hasPermissions;
  // The number of the inode if the entry is a hard link (of a file or a
  // directory), else 0.
  uint64_t linkInode;

  Storage storage;
  uint32_t compression; // the decmpfs type, 0 if none
  std::vector<VolumeExtent> extents; // of the data fork
  uint64_t forkSize;                 // the logical size of that fork
  // The attribute of COMPRESSED_ATTR. On an APFS volume also the target of a
  // symbolic link.
  std::vector<uint8_t> inlineData;
  // Of the content, for compressed files of the uncompressed content.
  DataHashes hashes;
  // Why the content cannot be read although the volume is not damaged, or
  // empty. An example is a file whose content is not in the image.
  std::string unreadable;
  // The resource fork, if walk() resolved it (see readResourceFork()). It is
  // in rsrcData if that is not empty, else in the extents.
  std::vector<VolumeExtent> rsrcExtents;
  std::vector<uint8_t> rsrcData;
  uint64_t rsrcSize;
  DataHashes rsrcHashes; // of the fork as it is stored
};

class VolumeVisitor {
public:
  enum Action {
    CONTINUE,
    SKIP, // for a directory: do not list what is in it
    STOP  // end the walk; walk() succeeds
  };

  virtual ~VolumeVisitor() {}

  // A directory is passed before its entries. The entry is valid during the
  // call only.
  virtual Action entry(const VolumeEntry &entry) = 0;
};

class Volume {
public:
  virtual ~Volume() {}

  Volume(const Volume &) = delete;
  Volume &operator=(const Volume &) = delete;

  bool isCaseSensitive() const { return caseSensitive; }
  uint32_t blockSize() const { return allocationSize; }
  const std::string &volumeName() const { return name; }

  // Calls the visitor for every entry below the root. Fails if the trees are
  // damaged; the entries that were passed before stay passed.
  virtual bool walk(VolumeVisitor &visitor, std::string &error) = 0;

  // Reads 'size' bytes of the content from 'offset'; the range must be inside
  // the size of the entry.
  virtual bool readFile(const VolumeEntry &entry, uint64_t offset,
                        uint8_t *buffer, size_t size,
                        std::string &error) const = 0;

  // The target of a symbolic link.
  virtual bool readLink(const VolumeEntry &entry, std::string &target,
                        std::string &error) const = 0;

  // Reads 'size' bytes of the resource fork from 'offset'; the range must be
  // inside entry.rsrcSize, which is 0 for an entry whose resource fork walk()
  // did not resolve. The bytes are those of the volume: the fork of a
  // compressed file has compressed data, for which no volume has a hash.
  virtual bool readResourceFork(const VolumeEntry &entry, uint64_t offset,
                                uint8_t *buffer, size_t size,
                                std::string &error) const = 0;

protected:
  Volume() : caseSensitive(false), allocationSize(0) {}

  // Set when the volume is opened.
  bool caseSensitive;
  uint32_t allocationSize;
  std::string name;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_VOLUME_H
