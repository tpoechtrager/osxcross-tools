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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_PACKAGE_CHECK_H
#define OSXCROSS_COMMON_TESTS_HARNESS_PACKAGE_CHECK_H

// Takes a finished package apart and compares its parts with each other.
// Apple's tools do not notice a Bom that does not fit the payload, so this
// runs on every package of the tests.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "common/formats/package/package-info.h"
#include "common/tests/harness/bom-reader.h"

namespace harness {

struct CheckedEntry {
  uint32_t mode, uid, gid;
  uint64_t mtime;
  std::string data; // of a file, or the target of a link
};

struct CheckedPackage {
  std::vector<std::string> members; // in the order of the heap
  package::PackageInfo info;
  std::map<std::string, CheckedEntry> payload; // by the names of the cpio
  BomContents bom;
  std::vector<std::string> scripts; // the names in the Scripts archive
};

// Reads the component package whose members are 'prefix' plus their names,
// and checks: the checksums of the members, that the Bom lists the entries of
// the payload with their mode, owner, time, size and checksum, and that the
// numbers of PackageInfo and of the Bom fit them. Returns what is wrong, or an
// empty string.
std::string checkPackage(const std::vector<uint8_t> &file,
                         const std::string &prefix, CheckedPackage &result);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_PACKAGE_CHECK_H
