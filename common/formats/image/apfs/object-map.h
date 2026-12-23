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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_MAP_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_MAP_H

// An object map: where the virtual objects of a container or of a volume are.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/image/apfs/btree.h"

namespace image {
namespace apfs {

struct MappedObject {
  uint64_t block;
  uint32_t size; // in bytes, a multiple of the block size
  bool noHeader; // the object has 32 zero bytes instead of its header
};

// Used by one thread at a time (see Tree).
class ObjectMap {
public:
  ObjectMap() : reader(nullptr) {}

  // 'block' is the block of the map. The reader and the cache must stay
  // valid. If the map is valid but cannot be used, 'unsupported' is set to
  // true.
  bool open(const ObjectReader &reader, NodeCache &cache, uint64_t block,
            bool &unsupported, std::string &error);

  // Finds the newest version of the object that is not above the transaction
  // of the container superblock. An object that is not there, deleted or
  // encrypted is an error.
  bool find(uint64_t id, MappedObject &object, std::string &error);

  // Finds and reads an object with a header. 'what' names it in messages.
  bool readObject(const char *what, uint64_t id, uint32_t type,
                  std::vector<uint8_t> &object, std::string &error);

  const Tree &entries() const { return tree; }

private:
  const ObjectReader *reader;
  Tree tree;
  std::unique_ptr<Cursor> cursor;
};

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_OBJECT_MAP_H
