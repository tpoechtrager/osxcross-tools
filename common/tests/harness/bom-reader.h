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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_BOM_READER_H
#define OSXCROSS_COMMON_TESTS_HARNESS_BOM_READER_H

// Reads Bom files for the tests, independently of the writer: it takes the
// layouts of mkbom too, such as trees whose nodes are not full.

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace harness {

struct BomPath {
  BomPath()
      : recordBlock(0), type(0), flags(0), mode(0), uid(0), gid(0), mtime(0),
        size(0), checksum(0) {}

  std::string path;           // ".", "./a/b"
  uint32_t recordBlock;       // hard links have the same one
  std::vector<uint8_t> record;
  uint8_t type;
  uint16_t flags;
  uint32_t mode, uid, gid, mtime;
  uint64_t size;              // with the value of Size64
  uint32_t checksum;
  std::string target;
  struct Arch {
    uint32_t cputype, cpusubtype, size, checksum;
  };
  std::vector<Arch> archs;
};

struct BomContents {
  std::vector<std::string> variables;
  std::vector<BomPath> paths; // in the order of lsbom
  uint32_t pathCount = 0;     // of BomInfo
  std::vector<std::pair<uint32_t, uint32_t>> totals; // cputype, size
  std::map<uint32_t, std::vector<std::string>> links; // by record block
  unsigned pathTreeDepth = 0;
};

bool readBom(const std::vector<uint8_t> &file, BomContents &bom,
             std::string &error);

// What lsbom prints.
std::string listBom(const BomContents &bom);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_BOM_READER_H
