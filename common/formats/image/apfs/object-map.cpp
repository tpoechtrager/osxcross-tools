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

#include "common/formats/image/apfs/object-map.h"

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

namespace {

enum MapFlag {
  MAP_ENCRYPTING = 0x02,
  MAP_DECRYPTING = 0x04,
  MAP_KEY_ROLLING = 0x08
};

enum EntryFlag {
  ENTRY_DELETED = 0x01,
  ENTRY_SAVED = 0x02,
  ENTRY_ENCRYPTED = 0x04,
  ENTRY_NO_HEADER = 0x08,
  ENTRY_CRYPTO_GENERATION = 0x10
};

const uint32_t KnownMapFlags = 0x1f;
const uint32_t KnownEntryFlags = ENTRY_DELETED | ENTRY_SAVED | ENTRY_ENCRYPTED |
                                 ENTRY_NO_HEADER | ENTRY_CRYPTO_GENERATION;

} // unnamed namespace

bool ObjectMap::open(const ObjectReader &reader, NodeCache &cache,
                     uint64_t block, bool &unsupported, std::string &error) {
  this->reader = &reader;
  cursor.reset();
  std::vector<uint8_t> map;

  if (!reader.readObject("object map", block, reader.blockSize(), block,
                         StoragePhysical | OBJECT_MAP, 0, map, error))
    return false;

  const uint32_t flags = util::readLE32(map.data() + 32);

  if ((flags & (MAP_ENCRYPTING | MAP_DECRYPTING | MAP_KEY_ROLLING)) != 0) {
    unsupported = true;
    error = "the encryption of the object map is being changed";
    return false;
  }

  if ((flags & ~KnownMapFlags) != 0) {
    unsupported = true;
    error = "the object map has unknown flags";
    return false;
  }

  // The range of transactions of a revert that has not ended.
  if (util::readLE64(map.data() + 72) != 0 ||
      util::readLE64(map.data() + 80) != 0) {
    unsupported = true;
    error = "the object map is being reverted to a snapshot";
    return false;
  }

  TreeSource source;
  source.what = "object map tree";
  source.type = util::readLE32(map.data() + 40);
  source.root = util::readLE64(map.data() + 48);
  source.subtype = OBJECT_MAP;
  source.format = KEY_PAIR;

  if (!tree.open(reader, cache, source, unsupported, error))
    return false;

  cursor.reset(new Cursor(tree));
  return true;
}

bool ObjectMap::find(uint64_t id, MappedObject &object, std::string &error) {
  if (!cursor->seekLast(Key(id, reader->transaction()), error))
    return false;

  if (!cursor->valid() || cursor->key().major != id) {
    error = "object " + std::to_string(id) + " is not in the object map";
    return false;
  }

  uint32_t size;
  const uint8_t *value = cursor->valueData(size);

  if (size != 16) {
    error = "wrong size of an entry of the object map";
    return false;
  }

  const uint32_t flags = util::readLE32(value);
  object.size = util::readLE32(value + 4);
  object.block = util::readLE64(value + 8);
  object.noHeader = (flags & ENTRY_NO_HEADER) != 0;
  const char *reason = nullptr;

  if ((flags & ENTRY_DELETED) != 0)
    reason = " is deleted";
  else if ((flags & ENTRY_ENCRYPTED) != 0)
    reason = " is encrypted";
  else if ((flags & ~KnownEntryFlags) != 0)
    reason = " has unknown flags";
  else if (object.size == 0 || object.size % reader->blockSize() != 0 ||
           !reader->contains(object.block, object.size / reader->blockSize()))
    reason = " is outside of the container";

  if (reason != nullptr) {
    error = "object " + std::to_string(id) + reason;
    return false;
  }

  return true;
}

bool ObjectMap::readObject(const char *what, uint64_t id, uint32_t type,
                           std::vector<uint8_t> &bytes, std::string &error) {
  MappedObject object;
  std::string reason;

  if (!find(id, object, reason)) {
    error = std::string("cannot find the ") + what + ": " + reason;
    return false;
  }

  if (object.noHeader || object.size > MaxBlockSize) {
    error = std::string("damaged ") + what + ": wrong size or no header";
    return false;
  }

  return reader->readObject(what, object.block, object.size, id,
                            StorageVirtual | type, 0, bytes, error);
}

} // namespace apfs
} // namespace image
