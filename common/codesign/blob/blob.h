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

#ifndef OSXCROSS_COMMON_CODESIGN_BLOB_BLOB_H
#define OSXCROSS_COMMON_CODESIGN_BLOB_BLOB_H

// The blobs of Apple's code signature format (<Security/CSCommonPriv.h>,
// cs_blobs.h in xnu): each starts with a big-endian magic number and its
// length. The container that several of them use is an indexed blob (a
// "SuperBlob" in Apple's sources): the magic, the length of the whole, the
// number of entries, an index of (type, offset) for each entry, and then the
// blobs. An embedded signature, a detached signature and a set of
// requirements are such containers. The meaning of the types (slots of a
// signature, kinds of requirements) is not known here.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace blob {

constexpr uint32_t MagicRequirement = 0xfade0c00;
constexpr uint32_t MagicRequirements = 0xfade0c01;
constexpr uint32_t MagicCodeDirectory = 0xfade0c02;
constexpr uint32_t MagicEmbeddedSignature = 0xfade0cc0;
constexpr uint32_t MagicDetachedSignature = 0xfade0cc1;
constexpr uint32_t MagicBlobWrapper = 0xfade0b01;
constexpr uint32_t MagicEntitlements = 0xfade7171;
constexpr uint32_t MagicDEREntitlements = 0xfade7172;
constexpr uint32_t MagicLaunchConstraint = 0xfade8181;

// The largest length that the profile of a SuperBlob accepts.
constexpr uint32_t MaxBlobSize = 0x10000000;

// The magic and the length, followed by the content.
util::Bytes make(uint32_t magic, const util::Bytes &content);

// The magic of a blob of at least 8 bytes; 0 otherwise.
uint32_t getMagic(const util::Bytes &blob);

// An entry of an indexed blob.
struct Entry {
  uint32_t type;      // the slot of a signature, the kind of a requirement
  util::Bytes payload; // the whole blob, with its magic and length
};

// An indexed blob with the entries in the given order.
util::Bytes makeSuperBlob(uint32_t magic, const std::vector<Entry> &entries);

// What parseSuperBlob() checks beyond the header: the readers of the two
// users do not agree on these, so they are parameters of the reader.
struct Profile {
  // The length field must be the size of the buffer. Otherwise it may be
  // smaller (the space for a signature in a Mach-O file usually is larger
  // than the signature).
  bool exactLength;
  // The largest length field; 0 for no limit.
  uint32_t maxLength;
  // The smallest length of a blob in the container.
  uint32_t minBlobLength;
  // The offset of an entry may point into the index.
  bool allowOffsetInIndex;
  // The blobs together must not be larger than the part of the buffer in
  // which they may start. Overlapping blobs could otherwise need far more
  // memory than the buffer.
  bool boundTotal;
};

// The profile of the SuperBlobs of code signatures: at most the size of the
// buffer and MaxBlobSize, blobs of at least 8 bytes behind the index that
// fit into the payload together.
constexpr Profile SuperBlobProfile = {false, MaxBlobSize, 8, false, true};

// The profile of a set of requirements: the buffer is the whole set, blobs of
// at least 12 bytes, which may start in the index. They may overlap, but not
// be larger than the set together.
constexpr Profile RequirementSetProfile = {true, 0, 12, true, true};

// Reads an indexed blob with this magic. 'size' is the size of the buffer.
// Fails if the buffer is not such a blob for the profile, with the message of
// the check that failed; 'entries' stay as they were then. The messages are
// those of a code signature ("the code signature is not a SuperBlob").
bool parseSuperBlob(const uint8_t *data, size_t size, uint32_t magic,
                    const Profile &profile, std::vector<Entry> &entries,
                    std::string &error);

// The entry of a type; nullptr if there is none.
const Entry *find(const std::vector<Entry> &entries, uint32_t type);

} // namespace blob

#endif // OSXCROSS_COMMON_CODESIGN_BLOB_BLOB_H
