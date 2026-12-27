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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_BOM_FIXTURES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_BOM_FIXTURES_H

// Bom files with records that writeBom() does not write, such as devices,
// damaged ones and an index of hard links.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace harness {

struct BomFixturePath {
  uint32_t parent;
  uint32_t number;
  std::string name;
  util::Bytes record;
};

// Block 1 of the files of makeBomFile() is empty.

// A record with metadata. 'extra' follows the fields that every record has.
util::Bytes makeBomRecord(uint8_t type, uint32_t mode, uint32_t uid,
                          uint32_t gid, uint32_t mtime, uint32_t size,
                          const util::Bytes &extra);

util::Bytes makeBomFile(const std::vector<BomFixturePath> &paths,
                        uint32_t largeRecordPath = 0, uint64_t largeSize = 0,
                        bool damagedLinkIndex = false);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_BOM_FIXTURES_H
