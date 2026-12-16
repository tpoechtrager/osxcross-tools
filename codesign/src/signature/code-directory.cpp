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

#include "signature/code-directory.h"

#include <cctype>
#include <cstdlib>

#include "signature/blob.h"

namespace signature {

size_t getHashSize(uint8_t hashType) {
  switch (hashType) {
  case HashTypeSHA1:
  case HashTypeSHA256Truncated:
    return 20;
  case HashTypeSHA256:
    return 32;
  case HashTypeSHA384:
    return 48;
  default:
    return 0;
  }
}

crypto::HashAlgorithm getHashAlgorithm(uint8_t hashType) {
  switch (hashType) {
  case HashTypeSHA1:
    return crypto::SHA1;
  case HashTypeSHA256:
  case HashTypeSHA256Truncated:
    return crypto::SHA256;
  case HashTypeSHA384:
    return crypto::SHA384;
  default:
    return crypto::UNKNOWN_HASH_ALGORITHM;
  }
}

std::string getHashTypeName(uint8_t hashType) {
  switch (hashType) {
  case HashTypeSHA1:
    return "sha1";
  case HashTypeSHA256:
    return "sha256";
  case HashTypeSHA256Truncated:
    return "sha256 (truncated)";
  case HashTypeSHA384:
    return "sha384";
  default:
    return "unknown";
  }
}

util::Bytes hashData(uint8_t hashType, const uint8_t *data, size_t size) {
  util::Bytes digest = crypto::hash(getHashAlgorithm(hashType), data, size);
  digest.resize(getHashSize(hashType));
  return digest;
}

namespace {

struct FlagName {
  uint32_t flag;
  const char *name;
};

// In the order of the bits. "library" is accepted for -o, too.
const FlagName FlagNames[] = {
    {FlagHost, "host"},
    {FlagAdhoc, "adhoc"},
    {FlagForceHard, "hard"},
    {FlagForceKill, "kill"},
    {FlagForceExpiration, "expires"},
    {FlagRestrict, "restrict"},
    {FlagEnforcement, "enforcement"},
    {FlagLibraryValidation, "library-validation"},
    {FlagRuntime, "runtime"},
    {FlagLinkerSigned, "linker-signed"},
};

} // unnamed namespace

std::string getFlagNames(uint32_t flags) {
  std::string names;

  for (const FlagName &flag : FlagNames) {
    if (flags & flag.flag)
      names += (names.empty() ? "" : ",") + std::string(flag.name);
  }

  return names;
}

bool parseFlags(const std::string &text, uint32_t &flags,
                std::string &error) {
  if (!text.empty() && isdigit(static_cast<unsigned char>(text[0]))) {
    char *end = nullptr;
    const unsigned long long value = strtoull(text.c_str(), &end, 0);

    if (*end || value > 0xffffffffu) {
      error = "invalid flags \"" + text + "\"";
      return false;
    }

    flags = static_cast<uint32_t>(value);
    return true;
  }

  uint32_t result = 0;
  size_t start = 0;

  while (start <= text.size()) {
    size_t comma = text.find(',', start);

    if (comma == std::string::npos)
      comma = text.size();

    const std::string name = text.substr(start, comma - start);
    uint32_t flag = name == "library" ? FlagLibraryValidation : 0;

    for (const FlagName &entry : FlagNames) {
      if (name == entry.name)
        flag = entry.flag;
    }

    if (!flag) {
      error = "invalid flag \"" + name + "\"";
      return false;
    }

    result |= flag;
    start = comma + 1;
  }

  flags = result;
  return true;
}

CodeDirectory::CodeDirectory()
    : version(VersionExecSegment), flags(0), hashType(HashTypeSHA256),
      platform(0), pageSizeLog2(12), codeLimit(0), execSegBase(0),
      execSegLimit(0), execSegFlags(0), runtime(0), preEncryptOffset(0),
      scatterOffset(0) {}

size_t CodeDirectory::getHashSize() const {
  return signature::getHashSize(hashType);
}

uint64_t CodeDirectory::getPageSize() const {
  return pageSizeLog2 ? uint64_t(1) << pageSizeLog2 : 0;
}

util::Bytes CodeDirectory::getSpecialSlot(uint32_t slot) const {
  if (slot == 0 || slot > specialSlots.size())
    return util::Bytes();

  const util::Bytes &hash = specialSlots[slot - 1];
  return hash.empty() ? util::Bytes(getHashSize(), 0) : hash;
}

namespace {

// The size of the fixed part of each version.
size_t getHeaderSize(uint32_t version) {
  if (version >= VersionLinkage)
    return 112;

  if (version >= VersionRuntime)
    return 96;

  if (version >= VersionExecSegment)
    return 88;

  if (version >= VersionCodeLimit64)
    return 64;

  if (version >= VersionTeamID)
    return 52;

  if (version >= VersionScatter)
    return 48;

  return 44;
}

} // unnamed namespace

util::Bytes CodeDirectory::encode() const {
  const size_t hashSize = getHashSize();
  const size_t headerSize = getHeaderSize(version);
  const size_t identOffset = headerSize;
  const bool hasTeam = !teamID.empty() && version >= VersionTeamID;
  const size_t teamOffset = identOffset + identifier.size() + 1;
  const size_t hashOffset = teamOffset + (hasTeam ? teamID.size() + 1 : 0) +
                            specialSlots.size() * hashSize;
  const size_t length = hashOffset + codeSlots.size() * hashSize;
  const bool largeLimit = codeLimit > 0xffffffffu;

  util::Bytes out;
  util::appendBE32(out, MagicCodeDirectory);
  util::appendBE32(out, static_cast<uint32_t>(length));
  util::appendBE32(out, version);
  util::appendBE32(out, flags);
  util::appendBE32(out, static_cast<uint32_t>(hashOffset));
  util::appendBE32(out, static_cast<uint32_t>(identOffset));
  util::appendBE32(out, static_cast<uint32_t>(specialSlots.size()));
  util::appendBE32(out, static_cast<uint32_t>(codeSlots.size()));
  util::appendBE32(out, largeLimit ? 0 : static_cast<uint32_t>(codeLimit));
  out.push_back(static_cast<uint8_t>(hashSize));
  out.push_back(hashType);
  out.push_back(platform);
  out.push_back(pageSizeLog2);
  util::appendBE32(out, 0); // spare2

  if (version >= VersionScatter)
    util::appendBE32(out, 0); // scatterOffset

  if (version >= VersionTeamID)
    util::appendBE32(out, hasTeam ? static_cast<uint32_t>(teamOffset) : 0);

  if (version >= VersionCodeLimit64) {
    util::appendBE32(out, 0); // spare3
    util::appendBE64(out, largeLimit ? codeLimit : 0);
  }

  if (version >= VersionExecSegment) {
    util::appendBE64(out, execSegBase);
    util::appendBE64(out, execSegLimit);
    util::appendBE64(out, execSegFlags);
  }

  if (version >= VersionRuntime) {
    util::appendBE32(out, runtime);
    util::appendBE32(out, preEncryptOffset);
  }

  if (version >= VersionLinkage)
    out.resize(112, 0); // the linkage fields, unused

  util::append(out, identifier);
  out.push_back(0);

  if (hasTeam) {
    util::append(out, teamID);
    out.push_back(0);
  }

  // The special slots are stored backwards: slot n first, slot 1 last.
  for (size_t i = specialSlots.size(); i > 0; --i) {
    const util::Bytes &hash = specialSlots[i - 1];
    util::append(out, hash.empty() ? util::Bytes(hashSize, 0) : hash);
  }

  for (const util::Bytes &hash : codeSlots)
    util::append(out, hash);

  return out;
}

namespace {

// A NUL-terminated string at 'offset' that ends inside the blob.
bool readString(const util::Bytes &blob, uint32_t offset, std::string &text) {
  if (offset >= blob.size())
    return false;

  const uint8_t *start = blob.data() + offset;
  const uint8_t *end = start;

  while (end < blob.data() + blob.size() && *end)
    ++end;

  if (end == blob.data() + blob.size())
    return false;

  text.assign(start, end);
  return true;
}

} // unnamed namespace

bool parseCodeDirectory(const util::Bytes &blob, CodeDirectory &directory,
                        std::string &error) {
  CodeDirectory result;

  if (blob.size() < 44 || util::readBE32(blob.data()) != MagicCodeDirectory ||
      util::readBE32(blob.data() + 4) != blob.size()) {
    error = "invalid CodeDirectory";
    return false;
  }

  const uint8_t *p = blob.data();
  result.version = util::readBE32(p + 8);
  result.flags = util::readBE32(p + 12);
  const uint32_t hashOffset = util::readBE32(p + 16);
  const uint32_t identOffset = util::readBE32(p + 20);
  const uint32_t specialCount = util::readBE32(p + 24);
  const uint32_t codeCount = util::readBE32(p + 28);
  result.codeLimit = util::readBE32(p + 32);
  const uint8_t hashSize = p[36];
  result.hashType = p[37];
  result.platform = p[38];
  result.pageSizeLog2 = p[39];

  if (result.version < VersionBase || (result.version >> 16) != 2 ||
      blob.size() < getHeaderSize(result.version)) {
    error = "unsupported CodeDirectory version " +
            std::to_string(result.version);
    return false;
  }

  if (hashSize == 0 || hashSize != signature::getHashSize(result.hashType)) {
    error = "unsupported hash type " + std::to_string(result.hashType);
    return false;
  }

  if (result.pageSizeLog2 > 31) {
    error = "invalid page size";
    return false;
  }

  uint32_t teamOffset = 0;

  if (result.version >= VersionScatter)
    result.scatterOffset = util::readBE32(p + 44);

  if (result.version >= VersionTeamID)
    teamOffset = util::readBE32(p + 48);

  if (result.version >= VersionCodeLimit64 && util::readBE64(p + 56))
    result.codeLimit = util::readBE64(p + 56);

  if (result.version >= VersionExecSegment) {
    result.execSegBase = util::readBE64(p + 64);
    result.execSegLimit = util::readBE64(p + 72);
    result.execSegFlags = util::readBE64(p + 80);
  }

  if (result.version >= VersionRuntime) {
    result.runtime = util::readBE32(p + 88);
    result.preEncryptOffset = util::readBE32(p + 92);
  }

  if (!readString(blob, identOffset, result.identifier) ||
      (teamOffset && !readString(blob, teamOffset, result.teamID))) {
    error = "invalid identifier in the CodeDirectory";
    return false;
  }

  if (hashOffset > blob.size() ||
      uint64_t(specialCount) * hashSize > hashOffset ||
      uint64_t(codeCount) * hashSize > blob.size() - hashOffset) {
    error = "the hashes are outside of the CodeDirectory";
    return false;
  }

  for (uint32_t slot = 1; slot <= specialCount; ++slot) {
    const uint8_t *hash = p + hashOffset - slot * hashSize;
    result.specialSlots.push_back(util::Bytes(hash, hash + hashSize));
  }

  for (uint32_t i = 0; i < codeCount; ++i) {
    const uint8_t *hash = p + hashOffset + uint64_t(i) * hashSize;
    result.codeSlots.push_back(util::Bytes(hash, hash + hashSize));
  }

  directory = result;
  return true;
}

std::vector<util::Bytes> hashPages(const uint8_t *data, uint64_t codeLimit,
                                   uint64_t pageSize, uint8_t hashType) {
  std::vector<util::Bytes> hashes;

  if (!codeLimit)
    return hashes;

  if (!pageSize) {
    hashes.push_back(hashData(hashType, data, codeLimit));
    return hashes;
  }

  for (uint64_t start = 0; start < codeLimit; start += pageSize) {
    const uint64_t size =
        codeLimit - start < pageSize ? codeLimit - start : pageSize;
    hashes.push_back(hashData(hashType, data + start, size));
  }

  return hashes;
}

util::Bytes getCDHash(const util::Bytes &blob, uint8_t hashType) {
  return hashData(hashType, blob.data(), blob.size());
}

} // namespace signature
