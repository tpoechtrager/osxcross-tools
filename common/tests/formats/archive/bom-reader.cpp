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

#include "common/formats/archive/bom-reader.h"

#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"
#include "common/tests/harness/bom-fixtures.h"
#include "test-framework/test.h"

namespace {

// The paths and the fields of the records, or the reason of the failure.
std::string list(const util::Bytes &bom) {
  const archive::MemorySource source(bom.data(), bom.size());
  archive::BomReader reader(source);
  std::string error, text;

  if (!reader.open(error) ||
      !reader.walk(
          [&](const std::string &path, const archive::BomRecord &record) {
            text += path + " " + std::to_string(record.type) + " " +
                    std::to_string(record.size) + " " + record.target + " " +
                    std::to_string(record.archs.size()) + "\n";
          },
          error))
    text += "error: " + error + "\n";

  return text;
}

util::Bytes directory() {
  return harness::makeBomRecord(2, 040755, 0, 0, 1, 64, util::Bytes());
}

// A file of 3 bytes with a checksum.
util::Bytes file() {
  util::Bytes extra;
  util::appendBE32(extra, 5);
  return harness::makeBomRecord(1, 0100644, 0, 0, 1, 3, extra);
}

util::Bytes link() {
  util::Bytes extra;
  util::appendBE32(extra, 1);
  util::appendBE32(extra, 4);
  extra.insert(extra.end(), {'a', 'b', 'c', 0});
  return harness::makeBomRecord(3, 0120755, 0, 0, 1, 3, extra);
}

std::vector<harness::BomFixturePath> tree() {
  return {{0, 1, ".", directory()},
          {1, 2, "d", directory()},
          {2, 3, "f", file()},
          {1, 4, "l", link()},
          // Beside ".", as in one Bom of Apple.
          {0, 5, "..", directory()},
          {5, 6, "x", file()}};
}

const char *const Listing = "./d 2 64  0\n./d/f 1 3  0\n./l 3 3 abc 0\n";

} // unnamed namespace

TEST("a Bom is listed from \".\", a directory before its entries") {
  CHECK_EQ(list(harness::makeBomFile(tree())),
           std::string(". 2 64  0\n") + Listing);
}

TEST("a size of 4 GiB or more is taken from Size64") {
  CHECK_CONTAINS(list(harness::makeBomFile(tree(), 3, 5000000000ull)),
                 "./d/f 1 5000000000  0\n");
}

TEST("a damaged index of hard links does not stop a listing") {
  CHECK_EQ(list(harness::makeBomFile(tree(), 0, 0, true)),
           std::string(". 2 64  0\n") + Listing);
}

TEST("a record of only the path has no other fields") {
  CHECK_EQ(list(harness::makeBomFile({{0, 1, ".", {2, 1, 0, 0}}})),
           ". 2 0  0\n");
}

TEST("a damaged record, a cycle and a path without a directory fail") {
  std::vector<harness::BomFixturePath> paths = tree();
  paths[2].record.resize(20);
  CHECK_CONTAINS(list(harness::makeBomFile(paths)),
                 "error: a record of the Bom is damaged");

  paths = tree();
  // "d" holds an entry with its own number.
  paths.push_back({2, 2, "again", directory()});
  CHECK_CONTAINS(list(harness::makeBomFile(paths)),
                 "error: the paths of the Bom form a cycle");

  paths = tree();
  paths.push_back({99, 100, "lost", file()});
  CHECK_CONTAINS(list(harness::makeBomFile(paths)),
                 "error: the Bom has paths without a directory");
}

TEST("the free list and the unused blocks of mkbom are accepted") {
  util::Bytes bom = harness::makeBomFile(tree());
  const uint32_t table = util::readBE32(&bom[16]);
  const uint32_t slots = util::readBE32(&bom[table]);
  // Block 1 has no content; mkbom sets all bits of such an entry.
  for (size_t i = 0; i < 8; ++i)
    bom[table + 4 + 8 + i] = 0xff;
  // One entry in the list of free blocks.
  bom[table + 4 + 8 * slots + 3] = 1;
  CHECK_EQ(list(bom), std::string(". 2 64  0\n") + Listing);
}

TEST("every truncation of a Bom fails") {
  const util::Bytes bom = harness::makeBomFile(tree(), 3, 5000000000ull);

  for (size_t size = 0; size < bom.size(); ++size)
    CHECK_CONTAINS(list(util::Bytes(bom.begin(), bom.begin() + size)),
                   "error: ");
}
