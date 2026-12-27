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


#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_READER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_READER_H

// Reads the Bom files of installer packages (bom.h), also those of mkbom and
// pkgbuild of macOS, and does not trust them. Only what a listing needs is
// read: the tree of the paths, their records and the sizes of 4 GiB or more.
// The indexes of the hard links, which Apple's tools leave damaged, are not.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "common/formats/archive/bom-store.h"
#include "common/formats/archive/bom.h"
#include "common/formats/archive/source.h"

namespace archive {

// Besides the types of BomType.
const unsigned BomDeviceType = 4;

struct BomRecord {
  BomRecord()
      : type(0), flags(0), mode(0), uid(0), gid(0), mtime(0), size(0),
        checksum(0) {}

  unsigned type; // of BomType, or BomDeviceType
  uint16_t flags;
  // All of the following are zero in a Bom with only paths ("mkbom -s").
  uint32_t mode;
  uint32_t uid;
  uint32_t gid;
  uint32_t mtime;
  uint64_t size;
  uint32_t checksum;  // of a device: its number
  std::string target; // of a symbolic link
  std::vector<BomArch> archs;
};

class BomReader {
public:
  // The source must outlive the reader.
  explicit BomReader(const Source &source);

  bool open(std::string &error);

  // Calls 'visit' with each path below and including ".", a directory before
  // its entries, as lsbom lists them. Fails for a damaged record and for
  // paths that no directory holds; 'visit' then already had the paths before.
  bool walk(const std::function<void(const std::string &path,
                                     const BomRecord &record)> &visit,
            std::string &error) const;

private:
  struct Path {
    uint32_t parent;
    uint32_t number;
    uint32_t record; // block
    std::string name;
  };

  bool readPaths(uint32_t head, std::string &error);
  bool readSizes(uint32_t head, std::string &error);
  bool readRecord(uint32_t block, BomRecord &record, std::string &error) const;

  BomStoreReader store;
  std::vector<Path> paths;              // sorted by parent and name
  std::map<uint32_t, uint64_t> sizes;   // by the block of the record
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_BOM_READER_H
