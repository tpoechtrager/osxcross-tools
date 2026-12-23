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

#include "common/codesign/requirements/requirements.h"
#include "common/codesign/blob/blob.h"
#include "test-framework/test.h"

namespace {

// The 32-bit words as big-endian bytes.
util::Bytes words(const std::vector<uint32_t> &values) {
  util::Bytes bytes;

  for (uint32_t value : values)
    util::appendBE32(bytes, value);

  return bytes;
}

util::Bytes join(util::Bytes a, const util::Bytes &b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

const char *const Generic = "invalid requirement set";

} // unnamed namespace

// What parseSet() accepts, as it is today (blob::RequirementSetProfile): the
// length field is the size of the buffer, a requirement needs at least 12
// bytes, a requirement may start in the index and the requirements may
// overlap, but not be larger than the set together. Every failure has the
// same message.
TEST("what a requirement set may look like") {
  const uint32_t magic = blob::MagicRequirements;
  // A requirement of 12 bytes: magic, length and the kind.
  const util::Bytes requirement = words({0xfade0c00, 12, 1});
  struct Case {
    const char *name;
    util::Bytes data;
    bool ok;
    size_t count;
  };

  const Case cases[] = {
      {"no entries", words({magic, 12, 0}), true, 0},
      {"one requirement",
       join(words({magic, 32, 1, 3, 20}), requirement), true, 1},
      {"two requirements",
       join(words({magic, 52, 2, 1, 28, 3, 40}),
            join(requirement, requirement)),
       true, 2},
      {"the magic of a requirement is not checked",
       join(words({magic, 32, 1, 3, 20}), words({0x11223344, 12, 1})), true, 1},
      {"an offset in the index",
       join(words({magic, 32, 1, 3, 12}), requirement), true, 1},
      {"two entries with the same requirement",
       join(words({magic, 40, 2, 3, 28, 4, 28}), requirement), true, 2},
      {"overlapping requirements",
       join(words({magic, 48, 2, 3, 28, 4, 36}),
            words({0xfade0c00, 16, 1, 12, 0})),
       true, 2},

      // Each entry would need memory for its own copy.
      {"three entries with a requirement of half the set",
       join(words({magic, 68, 3, 1, 36, 3, 36, 4, 36, 0xfade0c00, 32}),
            util::Bytes(24)),
       false, 0},
      {"empty", util::Bytes(), false, 0},
      {"shorter than the header", words({magic, 12}), false, 0},
      {"another magic", words({0xfade0cc0, 12, 0}), false, 0},
      {"the length field is smaller than the buffer",
       join(words({magic, 12, 0}), util::Bytes(8)), false, 0},
      {"the length field is larger than the buffer", words({magic, 13, 0}),
       false, 0},
      {"more entries than the index has room for",
       join(words({magic, 20, 2, 3, 20}), util::Bytes(4)), false, 0},
      {"a requirement of 8 bytes",
       join(words({magic, 28, 1, 3, 20}), words({0xfade0c00, 8})), false, 0},
      {"a requirement that ends after the buffer",
       join(words({magic, 32, 1, 3, 20}), words({0xfade0c00, 13, 1})), false,
       0},
      {"an offset less than 8 bytes before the end",
       join(words({magic, 32, 1, 3, 25}), requirement), false, 0},
      {"an offset beyond the end",
       join(words({magic, 32, 1, 3, 1000}), requirement), false, 0},
      {"the second requirement is invalid",
       join(words({magic, 52, 2, 1, 28, 3, 40}),
            join(requirement, words({0xfade0c00, 13, 1}))),
       false, 0},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    std::vector<blob::Entry> entries;
    blob::Entry old;
    old.type = 77;
    old.payload = util::Bytes(1, 7);
    entries.push_back(old);
    std::string error = "old";
    const bool ok = requirements::parseSet(c.data, entries, error);
    CHECK_EQ(ok, c.ok);

    if (c.ok) {
      // The error is cleared, the entries are replaced.
      CHECK_EQ(error, "");
      CHECK_EQ(entries.size(), c.count);
    } else {
      // The same message for every failure; the entries stay as they were.
      CHECK_EQ(error, Generic);
      REQUIRE(entries.size() == 1u);
      CHECK_EQ(entries[0].type, 77u);
    }
  }
}

TEST("the entries of a requirement set") {
  const util::Bytes first = words({0xfade0c00, 12, 1});
  const util::Bytes second = words({0xfade0c00, 16, 1, 0x99});
  const util::Bytes data = join(
      words({blob::MagicRequirements, 56, 2, 3, 28, 1, 40}),
      join(first, second));
  std::vector<blob::Entry> entries;
  std::string error;
  REQUIRE(requirements::parseSet(data, entries, error));
  REQUIRE(entries.size() == 2u);
  CHECK_EQ(entries[0].type, 3u);
  CHECK(entries[0].payload == first);
  CHECK_EQ(entries[1].type, 1u);
  CHECK(entries[1].payload == second);
}

// A set written with blob::makeSuperBlob() is read by parseSet().
TEST("a requirement set that the writer of the blobs made") {
  const util::Bytes first = words({0xfade0c00, 12, 1});
  const util::Bytes second = words({0xfade0c00, 16, 1, 0x99});
  const util::Bytes set = blob::makeSuperBlob(
      blob::MagicRequirements, {{3, first}, {1, second}});
  std::vector<blob::Entry> entries;
  std::string error;
  REQUIRE(requirements::parseSet(set, entries, error));
  REQUIRE(entries.size() == 2u);
  CHECK(entries[1].payload == second);
}

// The 256 MiB (0x10000000) of blob::MaxBlobSize are a limit of the SuperBlob
// profile only.
TEST("a requirement set is not limited to the size of a SuperBlob") {
  util::Bytes data(static_cast<size_t>(0x10000000) + 16);
  util::writeBE32(data.data(), blob::MagicRequirements);
  util::writeBE32(data.data() + 4, static_cast<uint32_t>(data.size()));
  std::vector<blob::Entry> entries;
  std::string error;
  CHECK(requirements::parseSet(data, entries, error));
  CHECK(entries.empty());
}
