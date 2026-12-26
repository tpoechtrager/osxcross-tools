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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_H

// Writes the Bom files of installer packages ("BOMStore"): the list of the
// paths with their mode, owner, time, size and checksum, as mkbom writes it.
// Nothing in the file depends on the host or on the time it is written.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace archive {

enum BomType { BOM_FILE = 1, BOM_DIRECTORY = 2, BOM_SYMLINK = 3 };

const size_t NoBomEntry = static_cast<size_t>(-1);

// One slice of a Mach-O file.
struct BomArch {
  uint32_t cputype;
  uint32_t cpusubtype;
  uint32_t size;
  uint32_t checksum;
};

struct BomEntry {
  BomEntry()
      : parent(NoBomEntry), type(BOM_FILE), mode(0), uid(0), gid(0), mtime(0),
        size(0), summed(true), checksum(0), universal(false),
        linkOf(NoBomEntry) {}

  size_t parent;          // the index of the directory; NoBomEntry for "."
  std::string name;
  BomType type;
  uint32_t mode;          // with the type bits
  uint32_t uid;
  uint32_t gid;
  uint32_t mtime;
  uint64_t size;          // of a directory: bomDirectorySize()
  bool summed;            // false for an entry without checksum
  uint32_t checksum;      // POSIX cksum, of a link that of its target
  std::string target;     // of a symbolic link
  std::vector<BomArch> archs;
  bool universal;         // 'archs' are the slices of a universal file
  size_t linkOf;          // the earlier entry that this is a hard link of
};

// The sum of one processor type, 0 for the files without slices.
struct BomTotal {
  uint32_t cputype;
  uint32_t size;
};

// The size that macOS reports for a directory with 'entries' entries.
uint64_t bomDirectorySize(size_t entries);

// The sums as mkbom stores them: the files without slices and the links
// first, then each processor type. A hard link counts once. Empty if there is
// neither a file nor a link.
std::vector<BomTotal> sumBomTotals(const std::vector<BomEntry> &entries);

// Writes the Bom of 'entries': the root "." first, each directory before its
// entries. Fails for entries that do not form such a tree and for a result of
// 4 GiB or more.
bool writeBom(const std::vector<BomEntry> &entries,
              const std::vector<BomTotal> &totals, std::vector<uint8_t> &bom,
              std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_H
