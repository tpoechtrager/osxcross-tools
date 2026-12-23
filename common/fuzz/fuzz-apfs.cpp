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

// libFuzzer target for image/apfs (see fuzz.cpp for the others). Errors in the
// input are fine; crashes, hangs and sanitizer reports are not.
//
// A random change of an APFS container breaks a checksum or a hash and tests
// nothing else. So the input is a list of changes of a small container, whose
// checksums and hashes are computed again after them. The first byte:
//
//   bit 0   the volume is sealed
//   bit 1   leaves with one record, so that the tree has more levels
//   bit 2   the checksums are not computed again
//   bit 7   the rest is a container and not a list of changes
//
// A change is the number of the block, the offset (little-endian, 16 bits),
// the number of bytes minus 1 (the lower 4 bits) and the bytes.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/apfs/file-system.h"
#include "common/tests/harness/apfs-image.h"

namespace {

using namespace image::apfs;
namespace built = harness::apfs;

built::Image::Options makeOptions(unsigned flags) {
  built::Image::Options options;
  options.sealed = (flags & 1) != 0;
  options.leafRecords = (flags & 2) != 0 ? 1 : 4;

  for (uint64_t id = 2; id < 8; id++) {
    options.records.push_back(built::makeRecord(id, RECORD_INODE));

    if (!options.sealed) {
      for (uint64_t offset = 0; offset < 3; offset++) {
        util::Bytes value;
        built::appendLE(value, 4096, 8);
        built::appendLE(value, built::DataBlock + 2 * offset, 8);
        built::appendLE(value, 0, 8);
        options.records.push_back(built::makeRecord(
            id, RECORD_FILE_EXTENT, built::numberLE(4096 * offset), value));
      }
    } else {
      options.extents.push_back(
          built::Image::Extent{id, 0, 8192, built::DataBlock});
      options.extents.push_back(built::Image::Extent{id, 8192, 4096, 0});
    }

    // Two names with one hash.
    for (const char *name : {"a", "b"}) {
      util::Bytes rest;
      built::appendLE(rest, 77 << 10 | 2, 4);
      util::append(rest, std::string(name, 2));
      options.records.push_back(built::makeRecord(id, RECORD_DIR_ENTRY, rest));
    }
  }

  return options;
}

void require(bool condition) {
  if (!condition)
    __builtin_trap();
}

void readVolume(Container &container, const VolumeInfo &info) {
  FileSystem files;
  std::string error;

  if (files.open(container, info, error) != OPENED) {
    require(!error.empty());
    return;
  }

  Cursor cursor(files.records());
  std::vector<Key> keys;
  bool ok = cursor.seek(Key(), error);

  while (ok && cursor.valid()) {
    uint32_t keySize;
    uint32_t valueSize;
    const uint8_t *data = cursor.keyData(keySize);
    const uint8_t *value = cursor.valueData(valueSize);
    require(keySize >= 8);
    // Copies, so that AddressSanitizer sees every byte.
    const util::Bytes copies[] = {util::Bytes(data, data + keySize),
                                  util::Bytes(value, value + valueSize)};
    require(copies[0].size() + copies[1].size() == keySize + valueSize);
    require(keys.empty() || !(cursor.key() < keys.back()));
    keys.push_back(cursor.key());
    ok = cursor.next(error);
  }

  require(ok || !error.empty());

  // If the whole tree is valid, every key is found.
  for (size_t i = 0; i < keys.size(); i++) {
    const Key &key = keys[(i * 7) % keys.size()];

    if (cursor.seek(key, error))
      require(cursor.valid() && cursor.key() == key);
    else
      require(!ok);

    if (cursor.seekLast(key, error))
      require(cursor.valid() && cursor.key() == key);
    else
      require(!ok);

    std::vector<Extent> extents;

    if (files.findExtents(key.major >> 4, 12288, 3, extents, error)) {
      uint8_t bytes[12288];
      require(extents.size() <= 3);
      require(files.readStream(extents, 0, bytes, sizeof(bytes), error));
    } else {
      require(!error.empty());
    }
  }
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size == 0)
    return 0;

  const unsigned flags = data[0];
  util::Bytes bytes;

  if ((flags & 0x80) != 0) {
    bytes.assign(data + 1, data + size);
  } else {
    static const built::Image Images[] = {
        built::Image(makeOptions(0)), built::Image(makeOptions(1)),
        built::Image(makeOptions(2)), built::Image(makeOptions(3))};
    built::Image image(Images[flags & 3]);

    for (size_t at = 1; at + 4 < size;) {
      const size_t offset = util::readLE16(data + at + 1) % built::BlockSize;
      uint8_t *block = image.block(data[at] % built::DataBlock);
      const size_t count = (data[at + 3] & 15) + 1;
      at += 4;

      for (size_t i = 0; i < count && at < size; i++)
        block[(offset + i) % built::BlockSize] = data[at++];
    }

    if ((flags & 4) == 0)
      image.finish();

    bytes.swap(image.data);
  }

  archive::MemorySource source(bytes);
  // A small cache, so that nodes are also read again.
  Container container(5 * 4096);
  std::string error;

  if (container.open(source, error) != OPENED) {
    require(!error.empty());
    return 0;
  }

  for (const VolumeInfo &info : container.volumes())
    readVolume(container, info);

  return 0;
}
