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
#include <vector>

namespace package {

namespace {

const size_t PieceSize = 1u << 20;

// Whether the file is still the one that was collected.
bool isUnchanged(const platform::TreeEntry &entry,
                 const platform::FileInfo &info) {
  return info.type == entry.type && info.size == entry.size &&
         info.device == entry.device && info.file == entry.file &&
         info.modificationTime ==
             entry.modificationTime * 1000000000 + entry.nanoseconds;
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

  if (!cpio.addEntry(header, error))
    return false;

  if (info.type == platform::FILE_SYMLINK)
    return cpio.writeData(reinterpret_cast<const uint8_t *>(info.link.data()),
                          info.link.size(), error);

  return info.type != platform::FILE_REGULAR ||
         addData(index, observer, error);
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

bool CpioEntries::addData(size_t index, compress::Sink *observer,
                          std::string &error) {
  const platform::TreeEntry &entry = tree.entries[index].info;
  const std::string name = "'" + printablePath(entry.path) + "'";
  platform::FileReader reader;
  platform::FileInfo info;

  if (!openEntry(tree, index, reader) ||
      !platform::getFileInfoBelow(tree.root, entry.path, info)) {
    error = "cannot read " + name;
    return false;
  }

  std::vector<uint8_t> buffer(
      static_cast<size_t>(std::min<uint64_t>(PieceSize, entry.size) + 1));
  bool same = isUnchanged(entry, info);

  for (uint64_t done = 0; same && done < entry.size;) {
    const size_t want = static_cast<size_t>(
        std::min<uint64_t>(buffer.size() - 1, entry.size - done));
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
  }

  if (!same || !platform::getFileInfoBelow(tree.root, entry.path, info) ||
      !isUnchanged(entry, info)) {
    error = name + " changed while it was packed";
    return false;
  }

  return true;
}

} // namespace package
