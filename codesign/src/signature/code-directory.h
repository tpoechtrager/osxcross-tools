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

#ifndef OSXCROSS_CODESIGN_SIGNATURE_CODE_DIRECTORY_H
#define OSXCROSS_CODESIGN_SIGNATURE_CODE_DIRECTORY_H

// The CodeDirectory: the hashes of the pages of the code and of the special
// slots, the identifier, the team ID and the flags. Its hash (the CDHash)
// identifies the signed code.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/util/bytes.h"
#include "common/crypto/crypto.h"

namespace signature {

// The hash types of a CodeDirectory.
constexpr uint8_t HashTypeSHA1 = 1;
constexpr uint8_t HashTypeSHA256 = 2;
constexpr uint8_t HashTypeSHA256Truncated = 3; // the first 20 bytes
constexpr uint8_t HashTypeSHA384 = 4;

// The size of the hashes of a type; 0 for an unknown type.
size_t getHashSize(uint8_t hashType);

// The algorithm behind a hash type; UNKNOWN_HASH_ALGORITHM for an unknown
// type.
crypto::HashAlgorithm getHashAlgorithm(uint8_t hashType);

// "sha1", "sha256", "sha256 (truncated)", "sha384"; "unknown" otherwise.
std::string getHashTypeName(uint8_t hashType);

// The hash of a type, truncated if the type is.
util::Bytes hashData(uint8_t hashType, const uint8_t *data, size_t size);

// The flags (codesign -o).
constexpr uint32_t FlagHost = 0x1;
constexpr uint32_t FlagAdhoc = 0x2;
constexpr uint32_t FlagForceHard = 0x100;
constexpr uint32_t FlagForceKill = 0x200;
constexpr uint32_t FlagForceExpiration = 0x400;
constexpr uint32_t FlagRestrict = 0x800;
constexpr uint32_t FlagEnforcement = 0x1000;
constexpr uint32_t FlagLibraryValidation = 0x2000;
constexpr uint32_t FlagRuntime = 0x10000;
constexpr uint32_t FlagLinkerSigned = 0x20000;

// The names in the order of the bits, joined by ",", as codesign -d prints
// them ("adhoc,runtime"); unknown bits are left out.
std::string getFlagNames(uint32_t flags);

// The value of codesign -o: names joined by "," or a number (decimal, 0x
// hexadecimal or 0 octal). Fails for an unknown name and names it in
// 'error'.
bool parseFlags(const std::string &text, uint32_t &flags,
                std::string &error);

// The flags of the executable segment.
constexpr uint64_t ExecSegMainBinary = 0x1;
constexpr uint64_t ExecSegAllowUnsigned = 0x10;
constexpr uint64_t ExecSegDebugger = 0x20;
constexpr uint64_t ExecSegJIT = 0x40;
constexpr uint64_t ExecSegSkipLibraryValidation = 0x80;
constexpr uint64_t ExecSegCanLoadCDHash = 0x100;
constexpr uint64_t ExecSegCanExecCDHash = 0x200;

// The versions of the format, each with the fields of the one before.
constexpr uint32_t VersionBase = 0x20001;
constexpr uint32_t VersionScatter = 0x20100;
constexpr uint32_t VersionTeamID = 0x20200;
constexpr uint32_t VersionCodeLimit64 = 0x20300;
constexpr uint32_t VersionExecSegment = 0x20400;
constexpr uint32_t VersionRuntime = 0x20500;
constexpr uint32_t VersionLinkage = 0x20600;

struct CodeDirectory {
  CodeDirectory();

  uint32_t version;
  uint32_t flags;
  std::string identifier;
  std::string teamID;          // empty if there is none
  uint8_t hashType;
  uint8_t platform;            // nonzero only for Apple's platform binaries
  uint8_t pageSizeLog2;        // 0: the code is one page
  uint64_t codeLimit;          // the bytes of the file that are hashed
  uint64_t execSegBase;        // VersionExecSegment
  uint64_t execSegLimit;
  uint64_t execSegFlags;
  uint32_t runtime;            // VersionRuntime: the SDK version, packed
  uint32_t preEncryptOffset;
  uint32_t scatterOffset;      // VersionScatter; read but never written

  // specialSlots[i] is the hash of special slot i + 1; an empty entry
  // stands for a slot without a blob and is written as zeros.
  std::vector<util::Bytes> specialSlots;
  std::vector<util::Bytes> codeSlots;

  size_t getHashSize() const;
  // The page size in bytes; 0 if the code is one page.
  uint64_t getPageSize() const;

  // The hash of special slot n (1, 2, ...), as stored; empty if the
  // directory has fewer slots.
  util::Bytes getSpecialSlot(uint32_t slot) const;

  // The blob, in the layout of 'version' (the fields of later versions
  // are left out, those of earlier ones are written).
  util::Bytes encode() const;
};

// Reads a CodeDirectory blob. Fails if its fields point outside of it.
bool parseCodeDirectory(const util::Bytes &blob, CodeDirectory &directory,
                        std::string &error);

// The hashes of the pages of data[0, codeLimit).
std::vector<util::Bytes> hashPages(const uint8_t *data, uint64_t codeLimit,
                                   uint64_t pageSize, uint8_t hashType);

// The CDHash: the hash of the CodeDirectory blob with its own hash type.
// Code signatures and requirements use its first 20 bytes.
util::Bytes getCDHash(const util::Bytes &blob, uint8_t hashType);

} // namespace signature

#endif // OSXCROSS_CODESIGN_SIGNATURE_CODE_DIRECTORY_H
