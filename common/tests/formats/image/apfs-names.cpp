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

// The expected values were measured on macOS 27.3 and are those of the
// standards (CRC-32C).

#include "common/formats/image/apfs/names.h"

#include "common/tests/harness/apfs-name-hashes.h"
#include "test-framework/test.h"

using image::apfs::checkAttributeName;
using image::apfs::checkName;
using image::apfs::checkVolumeName;
using image::apfs::getNameHash;
using image::apfs::getNameKey;

namespace {

std::string repeat(const std::string &text, size_t count) {
  std::string out;

  for (size_t i = 0; i < count; ++i)
    out += text;

  return out;
}

bool accepts(const std::string &name) {
  std::string error;
  return checkName(name, error);
}

std::string refusal(const std::string &name) {
  std::string error;
  CHECK(!checkName(name, error));
  return error;
}

} // unnamed namespace

TEST("CRC-32C of the check string") {
  const uint8_t text[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  CHECK_EQ(image::apfs::updateCrc32c(0xffffffff, text, sizeof(text)) ^
               0xffffffff,
           0xe3069283u);
}

TEST("APFS name hashes are those that macOS stores") {
  for (const harness::ApfsNameHash &entry : harness::ApfsNameHashes) {
    const std::string name = entry.name;
    std::string error;
    CHECK(checkName(name, error));

    if (entry.insensitive >= 0)
      CHECK_EQ(getNameHash(name, false),
               static_cast<uint32_t>(entry.insensitive));

    if (entry.sensitive >= 0)
      CHECK_EQ(getNameHash(name, true),
               static_cast<uint32_t>(entry.sensitive));
  }
}

TEST("APFS names collide after normalization and folding") {
  struct Pair {
    const char *a;
    const char *b;
    bool insensitive;
    bool sensitive;
  };
  const Pair pairs[] = {
      {"a", "A", true, false},
      {"\303\244", "a\314\210", true, true},          // precomposed, NFD
      {"\303\237", "ss", true, false},                // sharp s
      {"\357\254\201", "fi", true, false},            // ligature
      {"\304\260", "i\314\207", true, false},         // I with dot
      {"\304\260", "i", false, false},
      {"I", "\304\261", false, false},                // dotless i
      {"\342\204\252", "K", true, true},              // Kelvin sign
      {"\342\204\252", "k", true, false},
      {"a\314\201\314\243", "a\314\243\314\201", true, true},
      {"\352\260\200", "\341\204\200\341\205\241", true, true}, // Hangul
      {"\356\200\200", "\356\200\201", false, false},
      {"a", "a\342\200\214", false, false},           // zero width non-joiner
      {"\352\237\216", "\352\237\217", true, false},  // U+A7CE, Unicode 17
      {"\357\274\241", "A", false, false},            // fullwidth A
  };

  for (const Pair &pair : pairs) {
    CHECK_EQ(getNameKey(pair.a, false) == getNameKey(pair.b, false),
             pair.insensitive);
    CHECK_EQ(getNameKey(pair.a, true) == getNameKey(pair.b, true),
             pair.sensitive);
  }
}

TEST("APFS names have at most 255 UTF-16 units") {
  CHECK(accepts(repeat("x", 255)));
  CHECK_CONTAINS(refusal(repeat("x", 256)), "longer than 255");
  // 765 bytes.
  CHECK(accepts(repeat("\342\202\254", 255)));
  // Each emoji has two units.
  CHECK(accepts(repeat("\360\237\230\200", 127) + "y"));
  CHECK_CONTAINS(refusal(repeat("\360\237\230\200", 128)), "longer than 255");
}

TEST("APFS refuses unassigned code points") {
  // U+D7A4..U+D7AF, U+D7C7..U+D7CA and U+D7FC..U+D7FF are refused by macOS.
  CHECK_CONTAINS(refusal("\355\236\244"), "U+D7A4");
  CHECK_CONTAINS(refusal("\355\237\207"), "U+D7C7");
  CHECK_CONTAINS(refusal("\355\237\277"), "U+D7FF");
  CHECK(accepts("\355\236\243"));  // U+D7A3
  CHECK(accepts("\355\236\260"));  // U+D7B0
  CHECK(accepts("\355\237\213"));  // U+D7CB
  CHECK(accepts("\355\237\273"));  // U+D7FB
  CHECK(accepts("\356\200\200"));  // U+E000, private use
  CHECK_CONTAINS(refusal("\315\270"), "U+0378");
  CHECK_CONTAINS(refusal("a\341\253\236"), "U+1ADE");
  CHECK_CONTAINS(refusal("\357\277\277"), "U+FFFF");
}

TEST("APFS names that are not components of a path") {
  CHECK_CONTAINS(refusal(""), "empty");
  CHECK_CONTAINS(refusal(".."), "\"..\"");
  CHECK_CONTAINS(refusal("a/b"), "'/'");
  CHECK_CONTAINS(refusal(std::string("a\0b", 3)), "NUL");
  CHECK_CONTAINS(refusal("\377"), "UTF-8");
  // A surrogate.
  CHECK_CONTAINS(refusal("\355\240\200"), "UTF-8");
}

TEST("APFS attribute and volume names are limited in bytes") {
  std::string error;
  CHECK(checkAttributeName(repeat("a", 127), error));
  CHECK(!checkAttributeName(repeat("a", 128), error));
  CHECK_EQ(error, "the name is longer than 127 bytes");
  CHECK(!checkAttributeName("", error));
  CHECK(checkVolumeName(repeat("a", 255), error));
  CHECK(!checkVolumeName(repeat("a", 256), error));
  CHECK(checkVolumeName("a/b:c", error));
  CHECK(checkVolumeName("", error));
  CHECK(!checkVolumeName("a\315\270", error)); // U+0378
  CHECK_CONTAINS(error, "U+0378, which Unicode 17 does not assign");
  // Attribute names may have it, as on macOS.
  CHECK(checkAttributeName("a\315\270", error));
}
