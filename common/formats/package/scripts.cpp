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


#include "common/formats/package/scripts.h"

#include <algorithm>
#include <map>
#include <utility>

#include "common/formats/archive/cpio-writer.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/package/cpio-entries.h"

namespace package {

namespace {

typedef std::pair<uint64_t, uint64_t> FileKey;

// The entries of the folder 'top', 'top' first: a tree is in the order of a
// walk, so they follow it.
std::vector<size_t> entriesBelow(const Tree &tree, size_t top) {
  std::vector<size_t> below(1, top);

  for (size_t i = top + 1; i < tree.entries.size(); ++i) {
    if (tree.entries[i].parent < top)
      break;

    below.push_back(i);
  }

  return below;
}

} // unnamed namespace

Decision acceptScriptsEntry(const Tree &, const Entry &entry,
                            std::string &reason) {
  if (entry.info.type != platform::FILE_OTHER)
    return TAKE;

  const std::string name = "'" + printablePath(entry.info.path) + "'";

  if (entry.info.special == platform::SPECIAL_SOCKET) {
    reason = name + " is a socket and is not packed";
    return LEAVE_OUT;
  }

  reason = name + " is a FIFO or device, which a package cannot hold";
  return REFUSE;
}

bool packScripts(const Tree &tree, size_t top, std::vector<uint8_t> &packed,
                 std::string &error, int64_t maxTime) {
  const std::vector<size_t> below = entriesBelow(tree, top);
  std::map<FileKey, uint32_t> links;
  uint64_t bytes = 0;

  for (size_t i : below) {
    const platform::TreeEntry &info = tree.entries[i].info;

    if (info.type != platform::FILE_REGULAR)
      continue;

    ++links[FileKey(info.device, info.file)];

    if (info.size > MaxScriptsBytes - bytes) {
      error = "'" + printablePath(tree.entries[top].info.path) +
              "' has more than " + std::to_string(MaxScriptsBytes) +
              " bytes of files";
      return false;
    }

    bytes += info.size;
  }

  compress::MemorySink plain;
  archive::CpioWriter cpio(plain);
  CpioEntries entries(cpio, tree);
  const size_t skip = tree.entries[top].info.path.size();

  for (size_t i : below) {
    const Entry &entry = tree.entries[i];
    const platform::TreeEntry &info = entry.info;
    archive::CpioEntry header;
    header.name = "." + (i == top ? std::string()
                                  : "/" + info.path.substr(
                                              skip == 0 ? 0 : skip + 1));
    header.mtime = static_cast<uint64_t>(
        std::max<int64_t>(std::min(info.modificationTime, maxTime), 0));
    uint32_t nlink = 1;

    if (info.type == platform::FILE_DIRECTORY) {
      header.mode = 040000 | info.mode;
      nlink = entry.diskEntries + 2;
    } else if (info.type == platform::FILE_SYMLINK) {
      header.mode = 0120755;
    } else {
      header.mode = 0100000 | info.mode;
      nlink = links[FileKey(info.device, info.file)];
    }

    if (!entries.add(i, header, nlink, nullptr, error))
      return false;
  }

  return cpio.finish(error) &&
         compress::encodeGzipBlock(compress::GzipDefaultLevel,
                                   plain.bytes.data(), plain.bytes.size(),
                                   packed, error);
}

} // namespace package
