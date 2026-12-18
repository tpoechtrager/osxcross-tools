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

#include "common/tests/harness/python.h"
#include "signature/blob.h"
#include "test-framework/test.h"

namespace {

signature::CodeDirectory sample() {
  signature::CodeDirectory directory;
  directory.version = signature::VersionExecSegment;
  directory.flags = signature::FlagAdhoc;
  directory.identifier = "a";
  directory.hashType = signature::HashTypeSHA256;
  directory.pageSizeLog2 = 12;
  directory.codeLimit = 0x1234;
  directory.execSegBase = 0;
  directory.execSegLimit = 0x4000;
  directory.execSegFlags = signature::ExecSegMainBinary;
  directory.specialSlots.push_back(util::Bytes());
  directory.specialSlots.push_back(util::Bytes(32, 0x22));
  directory.codeSlots.push_back(util::Bytes(32, 0x33));
  directory.codeSlots.push_back(util::Bytes(32, 0x44));
  return directory;
}

} // unnamed namespace

// The layout of struct CS_CodeDirectory in xnu's cs_blobs.h.
TEST("the layout of a CodeDirectory") {
  const util::Bytes blob = sample().encode();
  const std::string expected =
      "fade0c02"                         // magic
      "000000da"                         // length: 88 + 2 + 2 * 32 + 2 * 32
      "00020400"                         // version
      "00000002"                         // flags
      "0000009a"                         // hashOffset: 88 + 2 + 2 * 32
      "00000058"                         // identOffset
      "00000002"                         // nSpecialSlots
      "00000002"                         // nCodeSlots
      "00001234"                         // codeLimit
      "20" "02" "00" "0c"                // hashSize, hashType, platform, page
      "00000000"                         // spare2
      "00000000"                         // scatterOffset
      "00000000"                         // teamOffset
      "00000000"                         // spare3
      "0000000000000000"                 // codeLimit64
      "0000000000000000"                 // execSegBase
      "0000000000004000"                 // execSegLimit
      "0000000000000001"                 // execSegFlags
      "6100" +                           // identifier
      std::string(64, '2') +             // special slot 2
      std::string(64, '0') +             // special slot 1 (none)
      std::string(64, '3') + std::string(64, '4');
  CHECK_EQ(util::toHex(blob), expected);
}

TEST("CodeDirectories of each version read back") {
  const uint32_t versions[] = {
      signature::VersionBase,         signature::VersionScatter,
      signature::VersionTeamID,       signature::VersionCodeLimit64,
      signature::VersionExecSegment,  signature::VersionRuntime,
      signature::VersionLinkage};

  for (uint32_t version : versions) {
    ut::Context context(std::to_string(version));
    signature::CodeDirectory directory = sample();
    directory.version = version;
    directory.teamID = "ABCDE12345";
    directory.runtime = 0x000e0000;
    directory.hashType = signature::HashTypeSHA1;
    directory.specialSlots.assign(7, util::Bytes(20, 0x55));
    directory.codeSlots.assign(3, util::Bytes(20, 0x66));

    const util::Bytes blob = directory.encode();
    signature::CodeDirectory read;
    std::string error;
    REQUIRE(signature::parseCodeDirectory(blob, read, error));
    CHECK_EQ(read.version, version);
    CHECK_EQ(read.identifier, "a");
    CHECK_EQ(read.teamID,
             version >= signature::VersionTeamID ? "ABCDE12345" : "");
    CHECK_EQ(read.codeLimit, 0x1234u);
    CHECK_EQ(read.execSegLimit,
             version >= signature::VersionExecSegment ? 0x4000u : 0u);
    CHECK_EQ(read.runtime,
             version >= signature::VersionRuntime ? 0x000e0000u : 0u);
    CHECK_EQ(read.specialSlots.size(), 7u);
    CHECK_EQ(read.codeSlots.size(), 3u);
    CHECK(read.getSpecialSlot(7) == util::Bytes(20, 0x55));
    CHECK(read.getSpecialSlot(8).empty());
    CHECK(read.encode() == blob);
  }
}

TEST("a code limit above 4 GiB uses codeLimit64") {
  signature::CodeDirectory directory = sample();
  directory.codeLimit = 0x123456789ull;
  const util::Bytes blob = directory.encode();
  CHECK_EQ(util::readBE32(blob.data() + 32), 0u);
  CHECK_EQ(util::readBE64(blob.data() + 56), 0x123456789ull);
  signature::CodeDirectory read;
  std::string error;
  REQUIRE(signature::parseCodeDirectory(blob, read, error));
  CHECK_EQ(read.codeLimit, 0x123456789ull);
}

TEST("damaged CodeDirectories") {
  const util::Bytes good = sample().encode();
  signature::CodeDirectory read;
  std::string error;

  struct Case {
    const char *name;
    size_t offset;
    uint32_t value;
    const char *error;
  };

  const Case cases[] = {
      {"length", 4, 0x10, "invalid CodeDirectory"},
      {"version", 8, 0x30000, "unsupported CodeDirectory version 196608"},
      {"hashOffset", 16, 0x7fffffff,
       "the hashes are outside of the CodeDirectory"},
      {"identOffset", 20, 0x1000, "invalid identifier in the CodeDirectory"},
      {"nCodeSlots", 28, 1000, "the hashes are outside of the CodeDirectory"},
      {"hash type", 36, 0x20090000, "unsupported hash type 9"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    util::Bytes blob = good;
    util::writeBE32(blob.data() + c.offset, c.value);
    CHECK(!signature::parseCodeDirectory(blob, read, error));
    CHECK_EQ(error, c.error);
  }
}

TEST("page hashes and the CDHash match hashlib") {
  util::Bytes data(0x2345);

  for (size_t i = 0; i < data.size(); ++i)
    data[i] = static_cast<uint8_t>(i * 31 + 7);

  std::string text;

  for (uint8_t type : {signature::HashTypeSHA1, signature::HashTypeSHA256,
                       signature::HashTypeSHA256Truncated,
                       signature::HashTypeSHA384}) {
    for (const util::Bytes &hash :
         signature::hashPages(data.data(), data.size(), 0x1000, type))
      text += util::toHex(hash) + " ";

    text += util::toHex(signature::hashPages(data.data(), data.size(), 0,
                                             type)[0]) +
            "\n";
  }

  const ut::RunResult python = harness::runPython(
      "import hashlib\n"
      "data = bytes((i * 31 + 7) % 256 for i in range(0x2345))\n"
      "for name, size in (('sha1', 20), ('sha256', 32), ('sha256', 20),\n"
      "                   ('sha384', 48)):\n"
      "    h = lambda d: hashlib.new(name, d).hexdigest()[:2 * size]\n"
      "    pages = [h(data[i:i + 0x1000]) for i in range(0, len(data),\n"
      "                                                 0x1000)]\n"
      "    print(' '.join(pages + [h(data)]))\n");
  CHECK_EQ(text, python.out);

  const util::Bytes blob = sample().encode();
  CHECK(signature::getCDHash(blob, signature::HashTypeSHA256) ==
        crypto::hash(crypto::SHA256, blob));
  CHECK_EQ(signature::getCDHash(blob, signature::HashTypeSHA1).size(), 20u);
}

TEST("flag names") {
  CHECK_EQ(signature::getFlagNames(0x2), "adhoc");
  CHECK_EQ(signature::getFlagNames(0x20002), "adhoc,linker-signed");
  CHECK_EQ(signature::getFlagNames(0x13302),
           "adhoc,hard,kill,enforcement,library-validation,runtime");
  CHECK_EQ(signature::getFlagNames(0x4), "");

  uint32_t flags = 0;
  std::string error;
  REQUIRE(signature::parseFlags("kill,hard,runtime", flags, error));
  CHECK_EQ(flags, 0x10300u);
  REQUIRE(signature::parseFlags("library", flags, error));
  CHECK_EQ(flags, signature::FlagLibraryValidation);
  REQUIRE(signature::parseFlags("0x10000", flags, error));
  CHECK_EQ(flags, 0x10000u);
  REQUIRE(signature::parseFlags("65536", flags, error));
  CHECK_EQ(flags, 0x10000u);
  CHECK(!signature::parseFlags("kill,fast", flags, error));
  CHECK_EQ(error, "invalid flag \"fast\"");
  CHECK(!signature::parseFlags("12x", flags, error));
}

TEST("hash types") {
  CHECK_EQ(signature::getHashSize(signature::HashTypeSHA256Truncated), 20u);
  CHECK_EQ(signature::getHashSize(9), 0u);
  CHECK_EQ(signature::getHashTypeName(signature::HashTypeSHA384), "sha384");
  CHECK(signature::getHashAlgorithm(9) == crypto::UNKNOWN_HASH_ALGORITHM);
}
