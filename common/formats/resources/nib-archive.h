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

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ARCHIVE_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ARCHIVE_H

// The NIBArchive container of compiled Interface Builder documents (.nib), as
// it is in the file. All integers of the header are little-endian 32-bit:
//
//   "NIBArchive", version (1), coder version (10), and count and offset of the
//   objects, keys, values and classes
//   objects:  class index, index of the first value, number of values
//   keys:     length, bytes
//   values:   key index, type byte, payload of the type
//   classes:  length of the name with its NUL, number of fallback classes,
//             their indices (32-bit), name, NUL
//   trailer:  "LNE\0" in the archives of UIKit, else nothing
//
// Other numbers are variable-length: 7 bits in each byte, the lowest first,
// with the high bit set on the last byte. The sections follow each other
// without gaps. The values are in the order of the objects; an object without
// values has 0 as the index of its first value.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace resources {

struct NibArchive {
  // The type bytes of the values.
  enum Type {
    INT8,
    INT16,
    INT32,
    INT64,
    BOOL_FALSE,
    BOOL_TRUE,
    FLOAT,
    DOUBLE,
    DATA,
    NIL,
    OBJECT
  };

  struct Class {
    std::string name;
    std::vector<uint32_t> fallbacks; // indices of classes
  };

  struct Value {
    uint32_t key; // index of 'keys'
    Type type;
    int64_t integer; // INT8 to INT64, and the object index of OBJECT
    double number;   // FLOAT and DOUBLE
    util::Bytes data;
  };

  struct Object {
    uint32_t classIndex;
    std::vector<Value> values;
  };

  std::vector<Class> classes;
  std::vector<std::string> keys;
  std::vector<Object> objects;
  util::Bytes trailer; // empty or "LNE\0"
};

// Objects, keys, values and classes of an archive together, so that a small
// file cannot make the reader use a large amount of memory.
const size_t MaxNibEntries = 10000000;

// Reads an archive. Only the form that Apple writes is accepted (see above),
// with variable-length numbers in their shortest form, so that
// writeNibArchive() gives the same bytes again.
bool parseNibArchive(const util::Bytes &data, NibArchive &archive,
                     std::string &error,
                     size_t maxEntries = MaxNibEntries);

// Fails for an index out of range, an integer that does not fit its type, a
// finite number that does not fit a float, a class name with a NUL, another
// trailer or a size above the 32-bit limits of the format.
bool writeNibArchive(const NibArchive &archive, util::Bytes &data,
                     std::string &error);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ARCHIVE_H
