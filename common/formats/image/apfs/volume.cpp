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

#include "common/formats/image/apfs/volume.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "common/base/util/text.h"
#include "common/formats/image/apfs/data-hashes.h"
#include "common/formats/image/apfs/records.h"
#include "common/formats/image/decmpfs.h"

namespace image {
namespace apfs {

namespace {

const char LinkAttribute[] = "com.apple.fs.symlink";
const char CompressionAttribute[] = "com.apple.decmpfs";
const char ForkAttribute[] = "com.apple.ResourceFork";

// The largest target of a symbolic link with its NUL. macOS allows 1024.
const size_t MaxLinkSize = 4096;

const int64_t NanosecondsPerSecond = 1000000000;

int64_t toSeconds(int64_t nanoseconds) {
  // Rounded down, as the seconds of a time before 1970 are.
  return nanoseconds / NanosecondsPerSecond -
         (nanoseconds % NanosecondsPerSecond < 0 ? 1 : 0);
}

// An attribute that the reader needs.
struct Attribute {
  Attribute() : present(false), isStream(false), stream(0), size(0) {}

  bool present;
  bool isStream;
  uint64_t stream;
  uint64_t size;
  std::vector<uint8_t> data; // if it is not a stream
};

// The entries of a directory. The names follow each other in one string,
// since a directory can have millions of them.
class Directory {
public:
  struct Child {
    uint64_t inode;
    uint32_t nameOffset;
    uint16_t nameSize;
    uint16_t type;
  };

  void add(const NameRecord &record) {
    children.push_back(Child{record.inode,
                             static_cast<uint32_t>(names.size()),
                             static_cast<uint16_t>(record.nameSize),
                             static_cast<uint16_t>(record.type)});
    names.append(record.name, record.nameSize);
  }

  // What add() needs for a record.
  static size_t cost(const NameRecord &record) {
    return sizeof(Child) + record.nameSize;
  }

  std::string name(const Child &child) const {
    return names.substr(child.nameOffset, child.nameSize);
  }

  // Puts the children into the order of their names. Fails if a name or a
  // directory is there twice.
  bool sort(std::string &error);

  std::vector<Child> children;

private:
  int compare(const Child &a, const Child &b) const {
    const int order = memcmp(names.data() + a.nameOffset,
                             names.data() + b.nameOffset,
                             std::min(a.nameSize, b.nameSize));
    return order != 0 ? order : a.nameSize - b.nameSize;
  }

  std::string names;
};

bool Directory::sort(std::string &error) {
  std::vector<uint64_t> directories;

  for (const Child &child : children) {
    if (child.type == TYPE_DIRECTORY)
      directories.push_back(child.inode);
  }

  std::sort(directories.begin(), directories.end());

  if (std::adjacent_find(directories.begin(), directories.end()) !=
      directories.end()) {
    error = "a directory with two names";
    return false;
  }

  std::sort(children.begin(), children.end(),
            [&](const Child &a, const Child &b) { return compare(a, b) < 0; });

  const auto twice = std::adjacent_find(
      children.begin(), children.end(),
      [&](const Child &a, const Child &b) { return compare(a, b) == 0; });

  if (twice != children.end()) {
    error = "two entries with the name '" + util::escape(name(*twice)) + "'";
    return false;
  }

  return true;
}

} // unnamed namespace

// One run of walk(). It has a cursor for the names and one for the inodes
// with their attributes, so that each stays near its last place.
class ApfsVolume::Walk {
public:
  Walk(ApfsVolume &volume, VolumeVisitor &visitor, std::string &error)
      : volume(volume), files(volume.files), limits(volume.limits),
        visitor(visitor), error(error), names(files.records()),
        inodes(files.records()), directoryBytes(0),
        firstRecord(files.recordsRead()), otherRecords(0), stopped(false) {}

  bool run() {
    InodeRecord root;
    return readInode(RootInode, root) &&
           (root.mode >> 12 == TYPE_DIRECTORY ||
            fail("the root is not a directory")) &&
           visitDirectory(RootInode, 0);
  }

private:
  // Sets the error to the path and 'reason' and returns false.
  bool fail(const std::string &reason);

  bool visitDirectory(uint64_t id, size_t depth);
  bool listDirectory(uint64_t id, Directory &directory, size_t &bytes);

  bool readInode(uint64_t id, InodeRecord &inode);
  bool fillEntry(const Directory::Child &child, uint64_t parent,
                 VolumeEntry &entry);
  bool fillFile(const InodeRecord &inode, VolumeEntry &entry);
  bool fillCompressed(const InodeRecord &inode, const Attribute &attribute,
                      const Attribute &fork, VolumeEntry &entry);
  bool fillLink(VolumeEntry &entry);
  bool fillFork(Attribute &fork, VolumeEntry &entry);

  // Finds the attribute 'first' and, if it is not null, 'second' of the inode
  // that readInode() read last.
  bool findAttributes(uint64_t id, const char *firstName, Attribute &first,
                      const char *secondName, Attribute &second);
  // Loads an attribute that is a data stream.
  bool loadAttribute(Attribute &attribute, size_t maxSize);

  bool findExtents(uint64_t stream, uint64_t size,
                   std::vector<VolumeExtent> &extents);
  // Does nothing if the data is not to be checked.
  bool findHashes(uint64_t stream, uint64_t size, DataHashes &hashes);
  bool checkRecords();

  ApfsVolume &volume;
  FileSystem &files;
  const Limits limits;
  VolumeVisitor &visitor;
  std::string &error;
  Cursor names;
  Cursor inodes;
  std::string path; // of the entry or directory that is read
  size_t directoryBytes;
  uint64_t firstRecord;
  uint64_t otherRecords;
  bool stopped;
};

bool ApfsVolume::Walk::fail(const std::string &reason) {
  error = path.empty() ? reason : "'" + util::escape(path) + "': " + reason;
  return false;
}

bool ApfsVolume::Walk::visitDirectory(uint64_t id, size_t depth) {
  if (depth > limits.depth)
    return fail("the directories are nested too deeply");

  Directory directory;
  size_t bytes = 0;

  if (!listDirectory(id, directory, bytes))
    return false;

  const size_t parentSize = path.size();

  for (const Directory::Child &child : directory.children) {
    path.resize(parentSize);

    if (parentSize != 0)
      path += '/';

    path += directory.name(child);
    VolumeEntry entry;

    if (!fillEntry(child, id, entry))
      return false;

    const VolumeVisitor::Action action = visitor.entry(entry);

    if (action == VolumeVisitor::STOP) {
      stopped = true;
      return true;
    }

    if (entry.type == VolumeEntry::DIRECTORY &&
        action != VolumeVisitor::SKIP) {
      if (!visitDirectory(child.inode, depth + 1))
        return false;

      if (stopped)
        return true;
    }
  }

  path.resize(parentSize);
  directoryBytes -= bytes;
  return true;
}

bool ApfsVolume::Walk::listDirectory(uint64_t id, Directory &directory,
                                     size_t &bytes) {
  const Key first = makeRecordKey(id, RECORD_DIR_ENTRY);

  if (!names.seek(first, error))
    return false;

  while (names.valid() && names.key().high == first.high) {
    uint32_t keySize;
    uint32_t valueSize;
    const uint8_t *key = names.keyData(keySize);
    const uint8_t *value = names.valueData(valueSize);
    NameRecord record;
    std::string reason;

    if (!parseName(key, keySize, value, valueSize, volume.hashedNames, record,
                   reason))
      return fail(reason);

    const size_t cost = Directory::cost(record);

    if (cost > limits.directoryBytes - directoryBytes)
      return fail("the directory has too many entries");

    directoryBytes += cost;
    bytes += cost;
    directory.add(record);

    if (!names.next(error))
      return false;
  }

  std::string reason;
  return directory.sort(reason) || fail(reason);
}

bool ApfsVolume::Walk::readInode(uint64_t id, InodeRecord &inode) {
  if (id > RecordIdMask)
    return fail("invalid number of an inode");

  const Key wanted = makeRecordKey(id, RECORD_INODE);

  if (!inodes.seek(wanted, error))
    return false;

  if (!inodes.valid() || !(inodes.key() == wanted))
    return fail("its inode is missing");

  uint32_t keySize;
  uint32_t valueSize;
  const uint8_t *key = inodes.keyData(keySize);
  const uint8_t *value = inodes.valueData(valueSize);
  std::string reason;
  return parseInode(key, keySize, value, valueSize, inode, reason) ||
         fail(reason);
}

bool ApfsVolume::Walk::fillEntry(const Directory::Child &child,
                                 uint64_t parent, VolumeEntry &entry) {
  if (child.inode < FirstUserInode)
    return fail("the number of its inode is reserved");

  InodeRecord inode;

  if (!readInode(child.inode, inode))
    return false;

  if (inode.mode >> 12 != child.type)
    return fail("its type is not that of its inode");

  entry.path = path;
  entry.mode = inode.mode;
  entry.uid = inode.owner;
  entry.gid = inode.group;
  entry.mtime = toSeconds(inode.modified);
  entry.fileId = child.inode;
  entry.hasPermissions = true;

  if (child.type == TYPE_DIRECTORY) {
    // A directory has no hard links, so that this keeps every directory at one
    // place and a walk out of loops.
    if (inode.parent != parent)
      return fail("the directory is not a child of the one that lists it");

    entry.type = VolumeEntry::DIRECTORY;
    return true;
  }

  // The parent in the inode of a file is that of only one of its links.
  if (inode.links > 1)
    entry.linkInode = child.inode;

  switch (child.type) {
  case TYPE_REGULAR:
    entry.type = VolumeEntry::FILE;
    return fillFile(inode, entry);
  case TYPE_SYMLINK:
    entry.type = VolumeEntry::SYMLINK;
    return fillLink(entry);
  default:
    entry.type = VolumeEntry::OTHER;
    return true;
  }
}

bool ApfsVolume::Walk::fillFile(const InodeRecord &inode, VolumeEntry &entry) {
  const bool compressed = (inode.bsdFlags & BsdCompressed) != 0;
  Attribute fork;
  Attribute compression;

  if (!findAttributes(entry.fileId, ForkAttribute, fork,
                      compressed ? CompressionAttribute : nullptr,
                      compression))
    return false;

  if ((inode.bsdFlags & BsdDataless) != 0)
    entry.unreadable = "the content of the file is not in the image";
  else if (inode.hasPreviousSize)
    entry.unreadable = "the file was being cut when the system stopped";

  entry.size = inode.streamSize;

  if (compressed) {
    if (!fillCompressed(inode, compression, fork, entry))
      return false;
  } else {
    entry.forkSize = inode.streamSize;

    if (entry.unreadable.empty() &&
        (!findExtents(inode.stream, entry.size, entry.extents) ||
         !findHashes(inode.stream, entry.size, entry.hashes)))
      return false;
  }

  return fillFork(fork, entry);
}

bool ApfsVolume::Walk::fillCompressed(const InodeRecord &inode,
                                      const Attribute &attribute,
                                      const Attribute &fork,
                                      VolumeEntry &entry) {
  const bool hasSize = (inode.flags & InodeHasUncompressedSize) != 0;

  if (hasSize)
    entry.size = inode.uncompressedSize;

  Attribute value = attribute;
  std::string reason;

  if (!loadAttribute(value, MaxDecmpfsAttribute))
    return false;

  if (!parseDecmpfs(value.data, entry, reason))
    return fail(reason);

  if (hasSize && entry.size != inode.uncompressedSize)
    return fail("the size of a compressed file is not that of its inode");

  // Without a stream the compressed data is in the tree, whose nodes have
  // hashes.
  if (entry.storage == VolumeEntry::COMPRESSED_RSRC && fork.isStream)
    return findHashes(fork.stream, entry.size, entry.hashes);

  return true;
}

bool ApfsVolume::Walk::fillLink(VolumeEntry &entry) {
  Attribute target;
  Attribute unused;

  if (!findAttributes(entry.fileId, LinkAttribute, target, nullptr, unused))
    return false;

  if (!target.present)
    return fail("a symbolic link without a target");

  if (!loadAttribute(target, MaxLinkSize))
    return false;

  std::vector<uint8_t> &data = target.data;

  // At least one byte and a NUL.
  if (data.size() < 2 || data.size() > MaxLinkSize ||
      std::find(data.begin(), data.end(), 0) != data.end() - 1)
    return fail("invalid target of a symbolic link");

  data.pop_back();
  entry.size = data.size();
  entry.inlineData.swap(data);
  return true;
}

bool ApfsVolume::Walk::fillFork(Attribute &fork, VolumeEntry &entry) {
  entry.rsrcSize = fork.size;

  if (!fork.isStream) {
    entry.rsrcData.swap(fork.data);
    return true;
  }

  if (!entry.unreadable.empty())
    return true;

  if (!findExtents(fork.stream, fork.size, entry.rsrcExtents))
    return false;

  // The hashes of a compressed file are those of its uncompressed content. If
  // the type of the compression is unknown, it is also unknown what they are.
  if (entry.storage == VolumeEntry::COMPRESSED_RSRC ||
      entry.storage == VolumeEntry::UNSUPPORTED)
    return true;

  return findHashes(fork.stream, fork.size, entry.rsrcHashes);
}

bool ApfsVolume::Walk::findAttributes(uint64_t id, const char *firstName,
                                      Attribute &first, const char *secondName,
                                      Attribute &second) {
  const uint64_t wanted = makeRecordKey(id, RECORD_XATTR).high;

  // The attributes follow the inode.
  if (!inodes.next(error))
    return false;

  while (inodes.valid() && inodes.key().high == wanted) {
    uint32_t keySize;
    uint32_t valueSize;
    const uint8_t *key = inodes.keyData(keySize);
    const uint8_t *value = inodes.valueData(valueSize);
    AttributeRecord record;
    std::string reason;

    if (!parseAttribute(key, keySize, value, valueSize, record, reason))
      return fail(reason);

    Attribute *attribute = nullptr;

    if (strcmp(record.name, firstName) == 0)
      attribute = &first;
    else if (secondName != nullptr && strcmp(record.name, secondName) == 0)
      attribute = &second;

    if (attribute != nullptr) {
      if (attribute->present)
        return fail(std::string("two attributes ") + record.name);

      attribute->present = true;
      attribute->isStream = record.isStream;
      attribute->stream = record.stream;
      attribute->size = record.size;

      if (!record.isStream)
        attribute->data.assign(record.data, record.data + record.size);
    }

    otherRecords++;

    if (!checkRecords() || !inodes.next(error))
      return false;
  }

  return true;
}

bool ApfsVolume::Walk::loadAttribute(Attribute &attribute, size_t maxSize) {
  if (!attribute.isStream)
    return true;

  if (attribute.size > maxSize)
    return fail("an attribute with a data stream is too large");

  otherRecords += attribute.size / 64;
  std::vector<VolumeExtent> extents;
  DataHashes hashes;

  if (!findExtents(attribute.stream, attribute.size, extents) ||
      !findHashes(attribute.stream, attribute.size, hashes))
    return false;

  const auto read = [&](uint64_t offset, uint8_t *buffer, size_t size,
                        std::string &reason) {
    return files.readStream(extents, offset, buffer, size, reason);
  };

  attribute.data.resize(static_cast<size_t>(attribute.size));
  std::string reason;
  const bool ok =
      hashes.present()
          ? readHashed(hashes, attribute.size, /*stored=*/true, read, 0,
                       attribute.data.data(), attribute.data.size(), reason)
          : read(0, attribute.data.data(), attribute.data.size(), reason);
  return ok || fail("cannot read an attribute: " + reason);
}

bool ApfsVolume::Walk::findExtents(uint64_t stream, uint64_t size,
                                   std::vector<VolumeExtent> &extents) {
  std::string reason;

  if (!files.findExtents(stream, size, MaxEntryExtents, extents, reason))
    return fail(reason);

  return checkRecords();
}

bool ApfsVolume::Walk::findHashes(uint64_t stream, uint64_t size,
                                  DataHashes &hashes) {
  if (!files.seal().sealed || !volume.verifyData)
    return true;

  std::string reason;

  if (!files.findHashes(stream, size, MaxEntryHashes, hashes, reason))
    return fail(reason);

  return checkRecords();
}

bool ApfsVolume::Walk::checkRecords() {
  if (files.recordsRead() - firstRecord + otherRecords > limits.records)
    return fail("the files of the volume have too many extents, hashes and "
                "attributes");

  return true;
}

ApfsVolume::ApfsVolume() : hashedNames(false), verifyData(true) {}

Result ApfsVolume::open(Container &container, const VolumeInfo &info,
                        std::string &error) {
  const Result result = files.open(container, info, error);

  if (result != OPENED)
    return result;

  caseSensitive = info.caseSensitive;
  allocationSize = container.blockSize();
  name = info.name;
  hashedNames = info.hashedNames;
  return OPENED;
}

bool ApfsVolume::walk(VolumeVisitor &visitor, std::string &error) {
  return Walk(*this, visitor, error).run();
}

bool ApfsVolume::readFile(const VolumeEntry &entry, uint64_t offset,
                          uint8_t *buffer, size_t size,
                          std::string &error) const {
  if (offset > entry.size || size > entry.size - offset) {
    error = "read beyond the end of a file";
    return false;
  }

  if (size == 0)
    return true;

  if (!entry.unreadable.empty()) {
    error = entry.unreadable;
    return false;
  }

  if (entry.type == VolumeEntry::SYMLINK) {
    memcpy(buffer, entry.inlineData.data() + offset, size);
    return true;
  }

  const bool plain = entry.storage == VolumeEntry::PLAIN;
  const auto read = [&](uint64_t at, uint8_t *part, size_t partSize,
                        std::string &reason) {
    if (plain)
      return files.readStream(entry.extents, at, part, partSize, reason);

    return readDecmpfs(
        entry,
        [&](uint64_t forkAt, uint8_t *forkPart, size_t forkSize,
            std::string &forkReason) {
          return readStoredFork(entry, forkAt, forkPart, forkSize, forkReason);
        },
        at, part, partSize, reason);
  };

  if (entry.hashes.present())
    return readHashed(entry.hashes, entry.size, /*stored=*/plain, read, offset,
                      buffer, size, error);

  return read(offset, buffer, size, error);
}

bool ApfsVolume::readLink(const VolumeEntry &entry, std::string &target,
                          std::string &error) const {
  if (entry.type != VolumeEntry::SYMLINK) {
    error = "not a symbolic link";
    return false;
  }

  target.assign(entry.inlineData.begin(), entry.inlineData.end());
  return true;
}

bool ApfsVolume::readResourceFork(const VolumeEntry &entry, uint64_t offset,
                                  uint8_t *buffer, size_t size,
                                  std::string &error) const {
  if (!entry.rsrcHashes.present() || offset > entry.rsrcSize ||
      size > entry.rsrcSize - offset)
    return readStoredFork(entry, offset, buffer, size, error);

  return readHashed(
      entry.rsrcHashes, entry.rsrcSize, /*stored=*/true,
      [&](uint64_t at, uint8_t *part, size_t partSize, std::string &reason) {
        return files.readStream(entry.rsrcExtents, at, part, partSize, reason);
      },
      offset, buffer, size, error);
}

// Reads the fork without a check of its hashes. The offset can come from a
// damaged file.
bool ApfsVolume::readStoredFork(const VolumeEntry &entry, uint64_t offset,
                                uint8_t *buffer, size_t size,
                                std::string &error) const {
  if (offset > entry.rsrcSize || size > entry.rsrcSize - offset) {
    error = "the read is not inside the resource fork";
    return false;
  }

  if (size == 0)
    return true;

  if (!entry.unreadable.empty()) {
    error = entry.unreadable;
    return false;
  }

  if (!entry.rsrcData.empty()) {
    memcpy(buffer, entry.rsrcData.data() + offset, size);
    return true;
  }

  return files.readStream(entry.rsrcExtents, offset, buffer, size, error);
}

} // namespace apfs
} // namespace image
