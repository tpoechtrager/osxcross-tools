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


#include "common/formats/package/cpio-entries.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace package {

namespace {

const size_t PieceSize = 1u << 20;

// The time of the entry in nanoseconds, limited to the range of int64_t like
// that of FileInfo.
int64_t getNanoseconds(const platform::TreeEntry &entry) {
  const int64_t billion = 1000000000;
  const int64_t max = std::numeric_limits<int64_t>::max();
  const int64_t min = std::numeric_limits<int64_t>::min();

  if (entry.modificationTime > max / billion)
    return max;

  if (entry.modificationTime < min / billion)
    return min;

  const int64_t seconds = entry.modificationTime * billion;
  return seconds > max - entry.nanoseconds ? max : seconds + entry.nanoseconds;
}

// Whether the file is still the one that was collected.
bool isUnchanged(const platform::TreeEntry &entry,
                 const platform::FileInfo &info) {
  return info.type == entry.type && info.size == entry.size &&
         info.device == entry.device && info.file == entry.file &&
         info.modificationTime == getNanoseconds(entry);
}

} // unnamed namespace

bool CpioEntries::add(size_t index, archive::CpioEntry header, uint32_t nlink,
                      compress::Sink *observer, std::string &error) {
  const platform::TreeEntry &info = tree.entries[index].info;
  header.nlink = nlink;
  header.ino = nextInode;

  if (info.type == platform::FILE_SYMLINK) {
    header.size = info.link.size();
  } else if (info.type == platform::FILE_REGULAR) {
    header.size = info.size;

    if (nlink > 1) {
      const std::pair<uint64_t, uint64_t> key(info.device, info.file);
      header.ino = inodes.insert(std::make_pair(key, nextInode)).first->second;
    }
  }

  if (header.ino == nextInode)
    ++nextInode;

  if (info.type == platform::FILE_REGULAR) {
    const bool split =
        segmentSize != 0 && nlink <= 1 && info.size / 8 >= segmentSize;
    return addFile(index, header, split ? segmentSize : info.size, observer,
                   error);
  }

  if (!cpio.addEntry(header, error))
    return false;

  return info.type != platform::FILE_SYMLINK ||
         cpio.writeData(reinterpret_cast<const uint8_t *>(info.link.data()),
                        info.link.size(), error);
}

bool CpioEntries::addCompanion(size_t index, archive::CpioEntry header,
                               uint32_t nlink,
                               const std::vector<uint8_t> &data,
                               std::string &error) {
  const platform::TreeEntry &info = tree.entries[index].info;
  header.nlink = nlink;
  header.ino = nextInode;
  header.size = data.size();

  if (info.type == platform::FILE_REGULAR && nlink > 1) {
    const std::pair<uint64_t, uint64_t> key(info.device, info.file);
    header.ino = inodes.insert(std::make_pair(key, nextInode)).first->second;
  }

  if (header.ino == nextInode)
    ++nextInode;

  return cpio.addEntry(header, error) &&
         cpio.writeData(data.data(), data.size(), error);
}

bool CpioEntries::addFile(size_t index, archive::CpioEntry header,
                          uint64_t segment, compress::Sink *observer,
                          std::string &error) {
  const platform::TreeEntry &entry = tree.entries[index].info;
  const std::string name = "'" + printablePath(entry.path) + "'";
  platform::FileReader reader;
  platform::FileInfo info;

  // What is read is what the open file says, not its name.
  if (!openEntry(tree, index, reader) || !reader.getInfo(info)) {
    error = "cannot read " + name;
    return false;
  }

  std::vector<uint8_t> buffer(
      static_cast<size_t>(std::min<uint64_t>(PieceSize, entry.size) + 1));
  bool same = isUnchanged(entry, info);

  header.size = std::min<uint64_t>(segment, entry.size);

  if (!cpio.addEntry(header, error))
    return false;

  for (uint64_t done = 0, left = header.size; same && done < entry.size;) {
    if (left == 0) {
      header.ino = nextInode++;
      header.size = left = std::min<uint64_t>(segment, entry.size - done);

      if (!cpio.addEntry(header, error))
        return false;
    }

    const size_t want = static_cast<size_t>(
        std::min<uint64_t>(buffer.size() - 1, left));
    size_t count = 0;

    if (!reader.read(done, buffer.data(), want, count)) {
      error = "cannot read " + name;
      return false;
    }

    if (count != want) {
      same = false;
      break;
    }

    if (observer != nullptr && !observer->write(buffer.data(), count)) {
      error = "cannot read " + name;
      return false;
    }

    if (!cpio.writeData(buffer.data(), count, error))
      return false;

    done += count;
    left -= count;
  }

  if (!same || !reader.getInfo(info) || !isUnchanged(entry, info) ||
      !platform::getFileInfoBelow(tree.root, entry.path, info) ||
      !isUnchanged(entry, info)) {
    error = name + " changed while it was packed";
    return false;
  }

  return true;
}

} // namespace package
