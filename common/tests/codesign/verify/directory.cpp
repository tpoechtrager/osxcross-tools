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

#include "common/codesign/verify/directory.h"

#include "test-framework/test.h"

namespace {

// A signature with a CodeDirectory of each hash type, in this order. The
// blob of a directory is one byte, its position.
signature::EmbeddedSignature makeSignature(
    const std::vector<uint8_t> &hashTypes) {
  signature::EmbeddedSignature embedded;

  for (size_t i = 0; i < hashTypes.size(); ++i) {
    signature::CodeDirectory directory;
    directory.hashType = hashTypes[i];
    directory.identifier = "d" + std::to_string(i);
    embedded.directories.push_back(directory);
    embedded.directoryBlobs.push_back(util::Bytes(1, static_cast<uint8_t>(i)));
  }

  return embedded;
}

} // unnamed namespace

TEST("the best CodeDirectory follows the priority of Apple's codesign") {
  // 4 is SHA-384, 3 truncated SHA-256, 2 SHA-256 and 1 SHA-1. The first
  // of SHA-384, SHA-256, truncated SHA-256 and SHA-1 wins, wherever it is
  // in the signature; directories of an unknown type come last.
  const struct {
    std::vector<uint8_t> types;
    size_t best;
  } cases[] = {
      {{1}, 0},          {{2}, 0},          {{3}, 0},
      {{4}, 0},          {{1, 2}, 1},       {{2, 1}, 0},
      {{1, 3}, 1},       {{3, 1}, 0},       {{3, 2}, 1},
      {{2, 3}, 0},       {{1, 4}, 1},       {{4, 1}, 0},
      {{2, 4}, 1},       {{4, 2}, 0},       {{3, 4}, 1},
      {{1, 2, 3, 4}, 3}, {{4, 3, 2, 1}, 0}, {{1, 3, 2}, 2},
      {{3, 1, 2, 4}, 3}, {{2, 3, 4}, 2},
      // The first of equal types.
      {{2, 2}, 0},       {{1, 2, 2}, 1},    {{2, 1, 2}, 0},
      {{1, 1, 4, 4}, 2},
      // No type of the list: the primary directory.
      {{9}, 0},          {{9, 7}, 0},       {{0, 5}, 0},
      // An unknown type next to a known one.
      {{9, 1}, 1},       {{1, 9}, 0},       {{9, 4, 7}, 1},
  };

  for (const auto &entry : cases) {
    std::string name;

    for (uint8_t type : entry.types)
      name += (name.empty() ? "" : ",") + std::to_string(type);

    ut::Context context(name);
    const signature::EmbeddedSignature embedded = makeSignature(entry.types);
    util::Bytes blob;
    const signature::CodeDirectory &best =
        verify::getBestDirectory(embedded, &blob);
    CHECK_EQ(best.identifier, "d" + std::to_string(entry.best));
    CHECK(&best == &embedded.directories[entry.best]);
    CHECK(blob == util::Bytes(1, static_cast<uint8_t>(entry.best)));
    // Without a blob.
    CHECK(&verify::getBestDirectory(embedded) ==
          &embedded.directories[entry.best]);
  }
}

TEST("the blob of the best CodeDirectory replaces the one that was passed") {
  const signature::EmbeddedSignature embedded = makeSignature({1, 4});
  util::Bytes blob(10, 0x77);
  verify::getBestDirectory(embedded, &blob);
  CHECK(blob == util::Bytes(1, 1));
}

TEST("the CodeDirectories are listed by hash type") {
  const struct {
    std::vector<uint8_t> types;
    std::vector<size_t> order;
  } cases[] = {
      {{1}, {0}},
      {{4, 1, 3, 2}, {1, 3, 2, 0}},
      {{1, 2, 3, 4}, {0, 1, 2, 3}},
      {{2, 1}, {1, 0}},
      // Equal types stay in the order of the signature.
      {{2, 1, 2, 1}, {1, 3, 0, 2}},
      {{4, 4, 4}, {0, 1, 2}},
      // An unknown type sorts by its number.
      {{9, 4, 1}, {2, 1, 0}},
  };

  for (const auto &entry : cases) {
    std::string name;

    for (uint8_t type : entry.types)
      name += (name.empty() ? "" : ",") + std::to_string(type);

    ut::Context context(name);
    CHECK(verify::getDirectoriesByHashType(makeSignature(entry.types)) ==
          entry.order);
  }

  CHECK(verify::getDirectoriesByHashType(makeSignature({})).empty());
}
