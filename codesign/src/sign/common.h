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

#ifndef OSXCROSS_CODESIGN_SIGN_COMMON_H
#define OSXCROSS_CODESIGN_SIGN_COMMON_H

// What the signatures of every kind of code share: the identifier, the
// flags, requirements, entitlements and constraints from the options or
// kept from the old signature, and the SuperBlob with the CMS signature.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "sign/options.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/embedded.h"

namespace sign {

struct Metadata {
  Metadata() : flags(0) {}

  std::string identifier;
  uint32_t flags; // with adhoc for ad-hoc signatures
  // Requirements, entitlements and constraints in slot order.
  std::vector<blob::Entry> blobs;
};

// The metadata of a new signature. 'old' is the old signature that
// --preserve-metadata keeps parts of; nullptr if there is none that may be
// used. 'derivedIdentifier' applies without -i and without a kept
// identifier. Entitlements are only added if the code 'takesEntitlements'.
// Without -o, the key CSFlags of 'infoPlist' (the Info.plist of the code,
// empty if there is none) sets the flags. Fails for a CSFlags that names no
// flags and for entitlements that cannot be encoded.
bool makeMetadata(const Options &options,
                  const signature::EmbeddedSignature *old,
                  const std::string &derivedIdentifier,
                  const util::Bytes &infoPlist, bool takesEntitlements,
                  Metadata &metadata,
                  std::string &error);

// The version of the CodeDirectory of a disk image or a detached signature:
// the lowest one with the fields in use, as in Apple's
// CodeDirectory::Builder. A code limit above 32 bits needs codeLimit64.
uint32_t getDirectoryVersion(uint64_t codeLimit, const std::string &teamID);

// The number of special slots: the highest slot of a blob, at least
// 'lowest'.
uint32_t countSpecialSlots(const std::vector<blob::Entry> &blobs,
                           uint32_t lowest);

// The SuperBlob of an embedded signature: the first CodeDirectory in slot
// 0, 'blobs', the other CodeDirectories in the alternate slots and the
// CMS signature of options.signer, which is empty for ad-hoc signatures.
// options.hashTypes has the hash type of each CodeDirectory. With -D,
// identification follows the CMS signature in a separate wrapper.
bool makeSignature(const Options &options,
                   const std::vector<util::Bytes> &directoryBlobs,
                   const std::vector<blob::Entry> &blobs,
                   util::Bytes &superBlob, std::string &error,
                   const util::Bytes &identification = util::Bytes());

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_COMMON_H
