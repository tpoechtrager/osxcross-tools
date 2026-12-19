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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_MACHO_FIXTURES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_MACHO_FIXTURES_H

// The Mach-O files that tests/scripts/gen-fixtures.py writes, with the
// values that it used for them (macho/manifest.txt).

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace harness {

// The path of a file in the data directory: "macho/arm64-exe".
std::string dataPath(const std::string &name);

// The content of macho/<name>; ends the test if it cannot be read.
util::Bytes readMachO(const std::string &name);

// The names of the thin Mach-O fixtures that can be signed (no object files
// and no damaged files), in the order of the manifest.
std::vector<std::string> signableMachOs();

// A value of the manifest line of macho/<name>, as text; ends the test if
// there is none.
std::string machoInfo(const std::string &name, const std::string &key);

// The same value as a number.
uint64_t machoNumber(const std::string &name, const std::string &key);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_MACHO_FIXTURES_H
