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


#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_CPIO_ENTRIES_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_CPIO_ENTRIES_H

// Writes entries of a collected tree into a cpio archive, as a payload and a
// Scripts archive have them: the inodes are numbered from 0, two names of one
// file have one inode and each has the data, and the data of a file is read
// again from the tree and must be the one that was collected.

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/formats/archive/cpio-writer.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/tree.h"

namespace package {

class CpioEntries {
public:
  // With 'segmentSize', a regular file of 8 * segmentSize bytes or more that
  // has one name is split (see segments.h).
  CpioEntries(archive::CpioWriter &cpio, const Tree &tree,
              uint64_t segmentSize = 0)
      : cpio(cpio), tree(tree), segmentSize(segmentSize), nextInode(0) {}

  // Adds the entry 'index' of the tree. 'header' has the name, mode, owner and
  // time; the inode, size and data are filled in. 'nlink' is the number of
  // names that the header gets; with more than one, names of the same file get
  // the same inode. 'observer', if not null, gets the bytes of a regular file
  // as they are written.
  bool add(size_t index, archive::CpioEntry header, uint32_t nlink,
           compress::Sink *observer, std::string &error);

  // Adds an entry that describes the entry 'index', such as its "._" file,
  // with 'data'. It gets the inode of 'index' if that is a regular file with
  // several names, as Apple's pkgbuild writes it.
  bool addCompanion(size_t index, archive::CpioEntry header, uint32_t nlink,
                    const std::vector<uint8_t> &data, std::string &error);

  // The next free inode, one more than the largest that was used.
  uint64_t getNextInode() const { return nextInode; }

private:
  // Writes the header, again with a new inode for each further segment of
  // 'segment' bytes, and the data of the file.
  bool addFile(size_t index, archive::CpioEntry header, uint64_t segment,
               compress::Sink *observer, std::string &error);

  archive::CpioWriter &cpio;
  const Tree &tree;
  const uint64_t segmentSize;
  std::map<std::pair<uint64_t, uint64_t>, uint64_t> inodes;
  uint64_t nextInode;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_CPIO_ENTRIES_H
