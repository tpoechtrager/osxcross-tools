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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_RECORDS_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_RECORDS_H

// The contents of the records of a file-system tree: names, inodes and
// attributes. The functions take the bytes of one record as a Cursor gives
// them, check them and set 'error' to what is wrong if they fail. What a
// result points to is in these bytes.
//
// The layouts are those of the Apple File System Reference (2020-06-22), with
// two differences that real images have: times are signed, and the size in
// the header of the extended fields does not include their descriptions.

#include <cstddef>
#include <cstdint>
#include <string>

namespace image {
namespace apfs {

// The type of a directory entry, which is also the upper 4 bits of the mode
// of its inode.
enum FileType {
  TYPE_DIRECTORY = 4,
  TYPE_REGULAR = 8,
  TYPE_SYMLINK = 10
};

// Lower numbers are reserved, among them that of the root directory.
const uint64_t FirstUserInode = 16;
const uint64_t RootInode = 2;

// An entry of a directory.
struct NameRecord {
  const char *name; // without the NUL
  size_t nameSize;
  uint64_t inode;
  uint32_t type;
};

// 'hashed' says whether the key has a hash of the name (KEY_RECORD_HASHED).
// The hash is not checked, the entry is where the B-tree has it. Fails for a
// name that is not one component of a path.
bool parseName(const uint8_t *key, size_t keySize, const uint8_t *value,
               size_t valueSize, bool hashed, NameRecord &record,
               std::string &error);

struct InodeRecord {
  uint64_t parent;
  uint64_t stream; // private_id: the data stream
  int64_t modified; // nanoseconds since 1970
  uint64_t flags;
  int32_t links; // for a directory the number of its entries
  uint32_t bsdFlags;
  uint32_t owner;
  uint32_t group;
  uint32_t mode; // with the type
  uint64_t uncompressedSize; // see InodeHasUncompressedSize
  bool hasStream;
  uint64_t streamSize; // 0 without a stream
  // The size to which a file has to be cut because of a crash.
  bool hasPreviousSize;
};

const uint64_t InodeHasUncompressedSize = 0x00040000;
// Flags of 'bsdFlags' (UF_COMPRESSED and SF_DATALESS of sys/stat.h).
const uint32_t BsdCompressed = 0x00000020;
const uint32_t BsdDataless = 0x40000000;

bool parseInode(const uint8_t *key, size_t keySize, const uint8_t *value,
                size_t valueSize, InodeRecord &record, std::string &error);

struct AttributeRecord {
  const char *name; // without the NUL
  size_t nameSize;
  // The value is a data stream, or else 'data'.
  bool isStream;
  uint64_t stream;
  uint64_t size;
  const uint8_t *data;
};

bool parseAttribute(const uint8_t *key, size_t keySize, const uint8_t *value,
                    size_t valueSize, AttributeRecord &record,
                    std::string &error);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_RECORDS_H
