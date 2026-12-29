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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAMES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAMES_H

// The names of files, attributes and volumes of APFS volumes. A name is stored
// as it is given, in UTF-8. Two names of a folder are the same if their NFD
// forms are equal, on a case-insensitive volume after full case folding; the
// key of a directory entry has a hash of that form. The tables are those of
// Unicode 17.0, with 20 code points that macOS takes and Unicode leaves
// unassigned.
//
// The check functions set 'error' to what is wrong with a name, without the
// name; the other functions take a name that passed checkName().

#include <cstddef>
#include <cstdint>
#include <string>

namespace image {
namespace apfs {

const size_t MaxNameUnits = 255; // UTF-16 code units, of the name as given
const size_t MaxAttributeNameBytes = 127;
const size_t MaxVolumeNameBytes = 255;

// The code points of valid UTF-8, without normalization.
std::u32string decodeName(const std::string &text);

// Valid UTF-8 without '/' and NUL, not "", "." or "..", only assigned code
// points and at most MaxNameUnits.
bool checkName(const std::string &name, std::string &error);

// Valid UTF-8 without NUL, not empty, at most MaxAttributeNameBytes.
bool checkAttributeName(const std::string &name, std::string &error);

// Valid UTF-8 of assigned code points without NUL, at most MaxVolumeNameBytes.
// '/' and ':' are stored as they are. An empty name passes.
bool checkVolumeName(const std::string &name, std::string &error);

// The form of a name that folders compare: two names collide if their keys are
// equal.
std::u32string getNameKey(const std::string &name, bool caseSensitive);

// The 22 bits of the hash in the key of a directory entry.
uint32_t getNameHash(const std::string &name, bool caseSensitive);

// CRC-32C (Castagnoli) without the final complement: start with 0xffffffff.
uint32_t updateCrc32c(uint32_t crc, const uint8_t *data, size_t size);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_NAMES_H
