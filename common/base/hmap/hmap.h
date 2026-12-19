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


#ifndef OSXCROSS_COMMON_BASE_HMAP_HMAP_H
#define OSXCROSS_COMMON_BASE_HMAP_HMAP_H

// Header maps (.hmap), which Xcode passes to Clang with -I and -iquote so
// that #include "foo.h" and #include <Name/foo.h> find the headers of a
// project without search paths. The format is the one that Clang reads
// (clang/include/clang/Lex/HeaderMapTypes.h), in little-endian byte order:
//
//   header   uint32 magic 0x686d6170 ('hmap', the bytes "pamh")
//            uint16 version 1, uint16 reserved 0
//            uint32 offset of the string table
//            uint32 number of entries (see getCountField()), uint32
//            number of buckets (a power of two), uint32 the longest
//            prefix + suffix (0 in the maps that Xcode writes)
//   buckets  uint32 key, prefix, suffix: offsets into the string table;
//            key 0 marks an empty bucket
//   strings  NUL-terminated; offset 0 is a NUL byte, so that no string
//            has the offset of an empty bucket
//
// A key is found in the bucket of its hash and, on a collision, in the
// following buckets. Keys compare without regard to ASCII case. The path
// of a header is prefix + suffix.

#include <cstdint>
#include <string>
#include <vector>

namespace hmap {

struct Entry {
  std::string key;    // "foo.h", "Name/foo.h"
  std::string prefix; // "/path/to/dir/"
  std::string suffix; // "foo.h"
};

// The hash of a key: the sum of its ASCII-lower-cased bytes times 13.
uint32_t hashKey(const std::string &key);

// The number that Xcode writes into the count field of the header: not the
// number of entries, but that number plus 0, 3, 9, 20, 42, 85 and 171 for
// 8 to 512 buckets (measured with hmap-count and hmap-count2). Each
// doubling adds a sixth of the buckets, rounded up, which fits all
// measured sizes and is used for larger ones. Clang does not read the
// field.
uint32_t getCountField(size_t entryCount, uint32_t bucketCount);

// The number of buckets for that many entries: the smallest power of two
// that is at least 8 and whose count field stays at most two thirds of
// it. This gives Xcode's 8 buckets for up to 5 entries, 16 for 6 and 7,
// 32 for 8 to 12, 64 for 13 to 22, 128 for 23 to 42, 256 for 44 to 80 and
// 512 for 100.
uint32_t getBucketCount(size_t entryCount);

// The bytes of a header map, as Xcode writes them. Of keys that differ only
// in ASCII case, the first one is kept. Strings that occur more than once
// are stored once, in the order of their first use: key, prefix, suffix of
// each entry.
std::string write(const std::vector<Entry> &entries);

// Reads a header map in either byte order. False with a message if the
// data is not a valid header map.
bool read(const std::string &data, std::vector<Entry> &entries,
          std::string &error);

// The path (prefix + suffix) of a key as Clang looks it up; empty if the
// map has no such key.
std::string lookup(const std::string &data, const std::string &key);

} // namespace hmap

#endif // OSXCROSS_COMMON_BASE_HMAP_HMAP_H
