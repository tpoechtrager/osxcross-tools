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

#include "policy/names.h"

#include "common/codesign/signature/code-directory.h"
#include "test-framework/test.h"

TEST("flag names") {
  CHECK_EQ(policy::getFlagNames(0x2), "adhoc");
  CHECK_EQ(policy::getFlagNames(0x20002), "adhoc,linker-signed");
  CHECK_EQ(policy::getFlagNames(0x13302),
           "adhoc,hard,kill,enforcement,library-validation,runtime");
  CHECK_EQ(policy::getFlagNames(0x4), "");

  uint32_t flags = 0;
  std::string error;
  REQUIRE(policy::parseFlags("kill,hard,runtime", flags, error));
  CHECK_EQ(flags, 0x10300u);
  REQUIRE(policy::parseFlags("library", flags, error));
  CHECK_EQ(flags, signature::FlagLibraryValidation);
  REQUIRE(policy::parseFlags("0x10000", flags, error));
  CHECK_EQ(flags, 0x10000u);
  REQUIRE(policy::parseFlags("65536", flags, error));
  CHECK_EQ(flags, 0x10000u);
  CHECK(!policy::parseFlags("kill,fast", flags, error));
  CHECK_EQ(error, "invalid flag \"fast\"");
  CHECK(!policy::parseFlags("12x", flags, error));
}

TEST("the flags of CSFlags in Info.plist") {
  uint32_t flags = 0;
  REQUIRE(policy::parseInfoPlistFlags(plist::makeString("kill,hard"), flags));
  CHECK_EQ(flags, 0x300u);
  REQUIRE(policy::parseInfoPlistFlags(plist::makeString("library-validation"),
                                      flags));
  CHECK_EQ(flags, 0x2000u);
  REQUIRE(policy::parseInfoPlistFlags(plist::makeInteger(0x100000), flags));
  CHECK_EQ(flags, 0x100000u);

  // Property lists have no octal integers.
  plist::Value integer = plist::makeInteger(0);
  integer.string = "0100";
  REQUIRE(policy::parseInfoPlistFlags(integer, flags));
  CHECK_EQ(flags, 100u);
  integer.string = "0x100";
  REQUIRE(policy::parseInfoPlistFlags(integer, flags));
  CHECK_EQ(flags, 0x100u);

  // codesign on macOS 26 refuses these.
  for (const char *text : {"", "none", "adhoc", "library", "Runtime",
                           "65536", "0x800", "kill,", "kill, hard"}) {
    ut::Context context(text);
    CHECK(!policy::parseInfoPlistFlags(plist::makeString(text), flags));
  }

  CHECK(!policy::parseInfoPlistFlags(plist::makeBoolean(true), flags));
  CHECK(!policy::parseInfoPlistFlags(plist::makeArray(), flags));
}

TEST("every flag name but adhoc is accepted as an option") {
  const struct {
    const char *name;
    uint32_t flag;
  } flagNames[] = {
      {"host", 0x1},          {"hard", 0x100},        {"kill", 0x200},
      {"expires", 0x400},     {"restrict", 0x800},
      {"enforcement", 0x1000}, {"library-validation", 0x2000},
      {"runtime", 0x10000},   {"linker-signed", 0x20000},
  };

  for (const auto &entry : flagNames) {
    ut::Context context(entry.name);
    uint32_t flags = 0;
    std::string error;
    REQUIRE(policy::parseFlags(entry.name, flags, error));
    CHECK_EQ(flags, entry.flag);
    CHECK_EQ(policy::getFlagNames(entry.flag), entry.name);
  }
}

TEST("the display names of the hash types") {
  CHECK_EQ(policy::getHashTypeName(signature::HashTypeSHA1), "sha1");
  CHECK_EQ(policy::getHashTypeName(signature::HashTypeSHA256), "sha256");
  CHECK_EQ(policy::getHashTypeName(signature::HashTypeSHA256Truncated),
           "sha256 (truncated)");
  CHECK_EQ(policy::getHashTypeName(signature::HashTypeSHA384), "sha384");
  CHECK_EQ(policy::getHashTypeName(0), "unknown");
  CHECK_EQ(policy::getHashTypeName(9), "unknown");
}

TEST("the option names of the hash types") {
  std::vector<uint8_t> types;
  REQUIRE(policy::parseHashTypes("sha1", types));
  CHECK(types == std::vector<uint8_t>(1, signature::HashTypeSHA1));

  // The option spells the truncated type with an underscore; the display
  // name is no option.
  types.clear();
  REQUIRE(policy::parseHashTypes("sha384,sha256_truncated,sha256,sha1",
                                 types));
  // In the order of the types, without repetitions.
  const uint8_t expected[] = {signature::HashTypeSHA1,
                              signature::HashTypeSHA256,
                              signature::HashTypeSHA256Truncated,
                              signature::HashTypeSHA384};
  CHECK(types == std::vector<uint8_t>(expected, expected + 4));

  types.clear();
  CHECK(!policy::parseHashTypes("sha256 (truncated)", types));
  CHECK(types.empty());

  for (const char *text : {"", "SHA1", "sha512", "sha1,", ",sha1", "md5"}) {
    ut::Context context(text);
    types.clear();
    CHECK(!policy::parseHashTypes(text, types));
  }

  // The types before the name that fails stay in the vector, and the
  // vector is appended to.
  types.assign(1, signature::HashTypeSHA384);
  CHECK(!policy::parseHashTypes("sha1,sha256,bogus", types));
  const uint8_t partial[] = {signature::HashTypeSHA384,
                             signature::HashTypeSHA1,
                             signature::HashTypeSHA256};
  CHECK(types == std::vector<uint8_t>(partial, partial + 3));
}

TEST("-o takes abbreviated names") {
  // Measured with Apple's codesign of macOS 27.
  const struct {
    const char *name;
    uint32_t flag;
  } names[] = {
      {"h", 0x1},        {"ha", 0x100},      {"ho", 0x1},
      {"k", 0x200},      {"e", 0x400},       {"ex", 0x400},
      {"en", 0x1000},    {"r", 0x800},       {"res", 0x800},
      {"ru", 0x10000},   {"run", 0x10000},   {"l", 0x2000},
      {"lib", 0x2000},   {"library-", 0x2000}, {"linker", 0x20000},
      {"run,lib", 0x12000},
  };

  uint32_t flags = 0;
  std::string error;

  for (const auto &entry : names) {
    ut::Context context(entry.name);
    REQUIRE(policy::parseFlags(entry.name, flags, error));
    CHECK_EQ(flags, entry.flag);
  }

  for (const char *name : {"a", "ad", "adhoc", "", "kill,", "runtimes"}) {
    ut::Context context(name);
    CHECK(!policy::parseFlags(name, flags, error));
  }
}
