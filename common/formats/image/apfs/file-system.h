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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FILE_SYSTEM_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FILE_SYSTEM_H

// The trees of one volume: the records of its files and directories, and the
// places of the file data.
//
//   apfs::Container container;
//   apfs::FileSystem files;
//   if (container.open(source, error) != apfs::OPENED ||
//       files.open(container, container.volumes()[0], error) != apfs::OPENED)
//     ...
//
//   apfs::Cursor cursor(files.records());
//   const apfs::Key first = apfs::makeRecordKey(id, apfs::RECORD_XATTR);
//   bool ok = cursor.seek(first, error);
//   while (ok && cursor.valid() && cursor.key().high == first.high) {
//     ... cursor.keyData(size), cursor.valueData(size)
//     ok = cursor.next(error);
//   }
//
// See container.h for the threads.
//
// What a sealed volume has that others do not: every node of its file-system
// tree has a hash, which is always checked, up to the root hash in the
// integrity object. Nothing here checks the signature of the root hash. The
// extents are in a tree of their own, whose nodes have checksums but no
// hashes: the hashes of the file data (the FILE_INFO records) cover them, see
// findHashes().

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/crypto/crypto.h"
#include "common/formats/image/apfs/btree.h"
#include "common/formats/image/apfs/container.h"
#include "common/formats/image/apfs/object-map.h"
#include "common/formats/image/volume.h"

namespace image {
namespace apfs {

// A run of blocks of a stream. A stream is covered by its extents without a
// gap, in the order of its bytes. Block 0 is a hole, which reads as zeros.
typedef VolumeExtent Extent;

// The most bytes that one hash of file data can cover. Reading one byte needs
// all of them. Images that were seen have at most 16 KiB.
const uint64_t MaxHashedSize = 1u << 20;

struct Seal {
  Seal()
      : sealed(false), broken(false), brokenTransaction(0),
        algorithm(crypto::UNKNOWN_HASH_ALGORITHM) {}

  bool sealed;
  // The volume was changed after it was sealed, by this transaction. It can
  // be read as long as the hashes of the nodes are right.
  bool broken;
  uint64_t brokenTransaction;
  // Of the nodes and the file data.
  crypto::HashAlgorithm algorithm;
  std::vector<uint8_t> rootHash;
};

class FileSystem {
public:
  FileSystem();

  FileSystem(const FileSystem &) = delete;
  FileSystem &operator=(const FileSystem &) = delete;

  // Opens the trees of 'info', one of the volumes of the container, which
  // must stay valid. Call it once. 'error' is set unless the result is
  // OPENED; it is info.unsupported if that is not empty.
  Result open(Container &container, const VolumeInfo &info, std::string &error);

  // All records but the extents of a sealed volume.
  const Tree &records() const { return recordTree; }

  const Seal &seal() const { return sealInfo; }

  // Finds the extents of the first 'size' bytes of a data stream. 'stream' is
  // the private_id of an inode or the xattr_obj_id of an attribute. Extents
  // that follow each other on the disk are joined. Fails if the stream has a
  // gap or fewer bytes, if an extent overlaps the one before it or is outside
  // of the container, or if there are more than 'maxExtents'.
  bool findExtents(uint64_t stream, uint64_t size, size_t maxExtents,
                   std::vector<Extent> &extents, std::string &error);

  // Finds the hashes of the 'size' bytes of content that a stream has on a
  // sealed volume. That is the content of the stream itself, but for the
  // resource fork of a compressed file it is the uncompressed content of the
  // file. Fails if a hash is damaged, covers more than MaxHashedSize bytes or
  // is behind the content, or if there are more than 'maxHashes'. Content
  // without a hash is not an error here, but when it is read (readHashed()).
  bool findHashes(uint64_t stream, uint64_t size, size_t maxHashes,
                  DataHashes &hashes, std::string &error);

  // How many records findExtents() and findHashes() have read so far, for a
  // limit of the work.
  uint64_t recordsRead() const { return passed; }

  // Reads 'size' bytes at 'offset' of a stream. The extents must cover them.
  bool readStream(const std::vector<Extent> &extents, uint64_t offset,
                  uint8_t *buffer, size_t size, std::string &error) const;

private:
  Result readSeal(const VolumeInfo &info, std::string &error);

  const ObjectReader *reader;
  ObjectMap map;
  Seal sealInfo;
  Tree recordTree;
  Tree extentTree; // only of a sealed volume
  std::unique_ptr<Cursor> extentCursor;
  std::unique_ptr<Cursor> hashCursor;
  uint64_t passed;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_FILE_SYSTEM_H
