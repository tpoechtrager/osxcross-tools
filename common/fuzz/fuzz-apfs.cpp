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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/apfs/file-system.h"
#include "common/formats/image/apfs/volume.h"
#include "common/tests/harness/apfs-image.h"

namespace {

using namespace image::apfs;
namespace built = harness::apfs;

// The content of the files 17 and 20.
const size_t FileSize = 12288;
const size_t ForkContentSize = 4000;
// The resource fork of file 20: a table of two offsets, 0xcc for a block that
// is not compressed, and the block.
const size_t ForkSize = 8 + 1 + ForkContentSize;

util::Bytes makeDecmpfs(unsigned type, uint64_t size) {
  util::Bytes bytes;
  util::append(bytes, std::string("fpmc"));
  built::appendLE(bytes, type, 4);
  built::appendLE(bytes, size, 8);
  return bytes;
}

// A file of every kind: a directory (16) with a hard link, a file with a hole
// (17), a symbolic link (18), a compressed file with its data in the attribute
// (19), one with its data in the resource fork (20), a file with a resource
// fork of its own (21) and one whose decmpfs attribute is a data stream (22).
built::Image::Options makeOptions(unsigned flags) {
  built::Image::Options options;
  options.sealed = (flags & 1) != 0;
  options.leafRecords = (flags & 2) != 0 ? 1 : 4;
  std::vector<built::Record> &records = options.records;

  const auto addStream = [&](uint64_t stream, uint64_t length, uint64_t block) {
    if (options.sealed)
      options.extents.push_back(
          built::Image::Extent{stream, 0, length, block});
    else
      records.push_back(built::makeExtent(stream, 0, length, block));
  };
  const auto addHash = [&](uint64_t stream, const util::Bytes &data) {
    if (options.sealed)
      records.push_back(built::makeHash(stream, 0, data));
  };
  const util::Bytes block(4096, built::DataBlock);

  records.push_back(built::makeInode(2, 1, 0040755, 0));
  // Two names with one hash.
  records.push_back(built::makeName(2, 77, "a", 16, 4));
  records.push_back(built::makeName(2, 77, "b", 17, 8));
  records.push_back(built::makeName(2, 78, "c", 18, 10));
  records.push_back(built::makeName(2, 79, "d", 19, 8));
  records.push_back(built::makeName(2, 80, "e", 20, 8));
  records.push_back(built::makeName(2, 81, "f", 21, 8));
  records.push_back(built::makeName(2, 82, "g", 22, 8));

  records.push_back(built::makeInode(16, 2, 0040755, 0));
  records.push_back(built::makeName(16, 5, "h", 17, 8));

  built::Record inode = built::makeInode(17, 2, 0100644, FileSize);
  inode.value[56] = 2; // the number of links
  records.push_back(inode);

  if (options.sealed) {
    options.extents.push_back(
        built::Image::Extent{17, 0, 4096, built::DataBlock});
    options.extents.push_back(built::Image::Extent{17, 4096, 4096, 0});
    options.extents.push_back(
        built::Image::Extent{17, 8192, 4096, built::DataBlock});
    records.push_back(built::makeHash(17, 0, block));
    records.push_back(built::makeHash(17, 4096, util::Bytes(4096)));
    records.push_back(built::makeHash(17, 8192, block));
  } else {
    records.push_back(built::makeExtent(17, 0, 4096, built::DataBlock));
    records.push_back(built::makeExtent(17, 4096, 4096, 0));
    records.push_back(built::makeExtent(17, 8192, 4096, built::DataBlock));
  }

  records.push_back(built::makeInode(18, 2, 0120755, 0));
  records.push_back(built::makeAttribute(18, "com.apple.fs.symlink",
                                         {'a', '/', 'h', 0}));

  records.push_back(built::makeInode(19, 2, 0100644, 0, 5));
  util::Bytes value = makeDecmpfs(3, 5);
  util::append(value, std::string("\xffhello"));
  records.push_back(built::makeAttribute(19, "com.apple.decmpfs", value));

  records.push_back(built::makeInode(20, 2, 0100644, 0, ForkContentSize));
  records.push_back(
      built::makeStreamAttribute(20, "com.apple.ResourceFork", 30, ForkSize));
  records.push_back(built::makeAttribute(20, "com.apple.decmpfs",
                                         makeDecmpfs(10, ForkContentSize)));

  records.push_back(built::makeInode(21, 2, 0100644, 0));
  records.push_back(built::makeAttribute(21, "com.apple.ResourceFork",
                                         util::Bytes(300, 'r')));

  records.push_back(built::makeInode(22, 2, 0100644, 0, 5));
  records.push_back(
      built::makeStreamAttribute(22, "com.apple.decmpfs", 31, value.size()));

  addStream(30, 4096, built::DataBlock + 1);
  util::Bytes content(ForkContentSize, 'k');
  content.resize(4096);
  addHash(30, content);
  addStream(31, 4096, built::DataBlock + 2);
  value.resize(4096);
  addHash(31, value);
  return options;
}

built::Image makeImage(unsigned flags) {
  built::Image image(makeOptions(flags));
  uint8_t *fork = image.block(built::DataBlock + 1);
  util::writeLE32(fork, 8);
  util::writeLE32(fork + 4, ForkSize);
  fork[8] = 0xcc;
  memset(fork + 9, 'k', ForkContentSize);

  uint8_t *attribute = image.block(built::DataBlock + 2);
  util::Bytes value = makeDecmpfs(3, 5);
  util::append(value, std::string("\xffhello"));
  value.resize(4096);
  memcpy(attribute, value.data(), value.size());
  return image;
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

    if (files.findExtents(key.high >> 4, 12288, 3, extents, error)) {
      uint8_t bytes[12288];
      require(extents.size() <= 3);
      require(files.readStream(extents, 0, bytes, sizeof(bytes), error));
    } else {
      require(!error.empty());
    }
  }
}

typedef std::function<bool(uint64_t offset, uint8_t *buffer, size_t size,
                           std::string &error)>
    ReadPart;

// The first bytes of 'size', at once and in parts. Returns false if they
// cannot be read.
bool readParts(uint64_t size, const ReadPart &read, util::Bytes &bytes) {
  std::string error;
  bytes.assign(static_cast<size_t>(std::min<uint64_t>(size, 70000)), 0);

  if (!read(0, bytes.data(), bytes.size(), error)) {
    require(!error.empty());
    return false;
  }

  for (size_t at = 0; at < bytes.size();) {
    util::Bytes part(std::min<size_t>(bytes.size() - at, 5000));
    require(read(at, part.data(), part.size(), error));
    require(memcmp(part.data(), &bytes[at], part.size()) == 0);
    at += part.size();
  }

  // The end of a larger file.
  if (size > bytes.size()) {
    uint8_t last[100];

    if (!read(size - sizeof(last), last, sizeof(last), error))
      require(!error.empty());
  }

  uint8_t byte;
  require(!read(size, &byte, 1, error));
  return true;
}

class Reader : public image::VolumeVisitor {
public:
  explicit Reader(const ApfsVolume &volume) : volume(volume) {}

  Action entry(const image::VolumeEntry &e) override {
    require(!e.path.empty() && e.path[0] != '/');
    // A path comes once, so that an extracted file is not written again.
    require(paths.insert(e.path).second);
    std::string error;
    util::Bytes content;

    if (e.type == image::VolumeEntry::SYMLINK) {
      std::string target;

      if (volume.readLink(e, target, error))
        require(!target.empty());
      else
        require(!error.empty());
    } else if (e.type == image::VolumeEntry::FILE) {
      const bool ok = readParts(
          e.size,
          [&](uint64_t offset, uint8_t *buffer, size_t size,
              std::string &reason) {
            return volume.readFile(e, offset, buffer, size, reason);
          },
          content);

      if (ok)
        contents[e.path] = content;
    }

    if (e.rsrcSize != 0)
      readParts(
          e.rsrcSize,
          [&](uint64_t offset, uint8_t *buffer, size_t size,
              std::string &reason) {
            return volume.readResourceFork(e, offset, buffer, size, reason);
          },
          content);

    return CONTINUE;
  }

  std::map<std::string, util::Bytes> contents;

private:
  const ApfsVolume &volume;
  std::set<std::string> paths;
};

// Returns the number of files whose content was read.
size_t readFiles(Container &container, const VolumeInfo &info) {
  std::map<std::string, util::Bytes> checked;

  for (bool verify : {true, false}) {
    ApfsVolume volume;
    ApfsVolume::Limits limits;
    limits.depth = 20;
    limits.directoryBytes = 1u << 20;
    limits.records = 10000;
    volume.setLimits(limits);
    volume.setVerifyData(verify);
    std::string error;

    if (volume.open(container, info, error) != OPENED) {
      require(!error.empty());
      return 0;
    }

    Reader reader(volume);
    const bool ok = volume.walk(reader, error);
    require(ok || !error.empty());

    if (verify) {
      checked.swap(reader.contents);
      continue;
    }

    // What has the right hash is the same without the check.
    for (const auto &file : checked) {
      const auto it = reader.contents.find(file.first);
      require(it != reader.contents.end() && it->second == file.second);
    }
  }

  return checked.size();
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
    static const built::Image Images[] = {makeImage(0), makeImage(1),
                                          makeImage(2), makeImage(3)};
    built::Image image(Images[flags & 3]);

    for (size_t at = 1; at + 4 < size;) {
      const size_t offset = util::readLE16(data + at + 1) % built::BlockSize;
      uint8_t *block = image.block(data[at] % built::BlockCount);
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

  for (const VolumeInfo &info : container.volumes()) {
    readVolume(container, info);
    const size_t files = readFiles(container, info);
    // The container as it is built is valid.
    require(size != 1 || (flags & 0x80) != 0 || files == 6);
  }

  return 0;
}
