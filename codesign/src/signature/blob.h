/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_SIGNATURE_BLOB_H
#define OSXCROSS_CODESIGN_SIGNATURE_BLOB_H

// The blobs of Apple's code signature format (<Security/CSCommonPriv.h>,
// cs_blobs.h in xnu): each starts with a big-endian magic number and its
// length. A SuperBlob indexes other blobs by their slot.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/util/bytes.h"

namespace signature {

constexpr uint32_t MagicRequirement = 0xfade0c00;
constexpr uint32_t MagicRequirements = 0xfade0c01;
constexpr uint32_t MagicCodeDirectory = 0xfade0c02;
constexpr uint32_t MagicEmbeddedSignature = 0xfade0cc0;
constexpr uint32_t MagicDetachedSignature = 0xfade0cc1;
constexpr uint32_t MagicBlobWrapper = 0xfade0b01;
constexpr uint32_t MagicEntitlements = 0xfade7171;
constexpr uint32_t MagicDEREntitlements = 0xfade7172;
constexpr uint32_t MagicLaunchConstraint = 0xfade8181;

// The slots of the embedded signature. 1 to 11 are also the special slots
// of the CodeDirectory, which hold the hashes of these blobs or files.
constexpr uint32_t SlotCodeDirectory = 0;
constexpr uint32_t SlotInfo = 1;
constexpr uint32_t SlotRequirements = 2;
constexpr uint32_t SlotResources = 3;
constexpr uint32_t SlotApplication = 4;
constexpr uint32_t SlotEntitlements = 5;
constexpr uint32_t SlotRepSpecific = 6;
constexpr uint32_t SlotDEREntitlements = 7;
constexpr uint32_t SlotLaunchConstraintSelf = 8;
constexpr uint32_t SlotLaunchConstraintParent = 9;
constexpr uint32_t SlotLaunchConstraintResponsible = 10;
constexpr uint32_t SlotLibraryConstraint = 11;
constexpr uint32_t SlotAlternateCodeDirectories = 0x1000;
constexpr uint32_t AlternateCodeDirectoryLimit = 5;
constexpr uint32_t SlotSignature = 0x10000;
constexpr uint32_t SlotIdentification = 0x10001;

// Blobs that are larger are rejected when they are read.
constexpr uint32_t MaxBlobSize = 0x10000000;

// The magic and the length, followed by the content.
util::Bytes makeBlob(uint32_t magic, const util::Bytes &content);

// The magic of a blob of at least 8 bytes; 0 otherwise.
uint32_t getBlobMagic(const util::Bytes &blob);

struct BlobEntry {
  uint32_t slot;
  util::Bytes blob; // the whole blob, with its magic and length
};

// A SuperBlob with the blobs in the given order.
util::Bytes makeSuperBlob(uint32_t magic,
                          const std::vector<BlobEntry> &entries);

// Reads a SuperBlob with this magic. 'size' may be larger than the
// SuperBlob (the space for a signature in a Mach-O file usually is).
// Fails if a blob does not fit into the SuperBlob or a length is invalid.
bool parseSuperBlob(const uint8_t *data, size_t size, uint32_t magic,
                    std::vector<BlobEntry> &entries, std::string &error);

// The entry of a slot; nullptr if there is none.
const BlobEntry *findBlob(const std::vector<BlobEntry> &entries,
                          uint32_t slot);

} // namespace signature

#endif // OSXCROSS_CODESIGN_SIGNATURE_BLOB_H
