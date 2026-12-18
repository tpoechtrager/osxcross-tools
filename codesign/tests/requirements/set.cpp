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

#include "requirements/requirements.h"
#include "signature/blob.h"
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

// What parseSet() accepts, as it is today. It is the same container as a
// SuperBlob with other limits: the length field is the size of the buffer, a
// requirement needs at least 12 bytes, a requirement may start in the index
// and the requirements may overlap. Every failure has the same message.
TEST("what a requirement set may look like") {
  const uint32_t magic = signature::MagicRequirements;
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
    std::vector<std::pair<uint32_t, util::Bytes>> entries;
    entries.push_back(std::make_pair(77u, util::Bytes(1, 7)));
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
      CHECK_EQ(entries[0].first, 77u);
    }
  }
}

TEST("the entries of a requirement set") {
  const util::Bytes first = words({0xfade0c00, 12, 1});
  const util::Bytes second = words({0xfade0c00, 16, 1, 0x99});
  const util::Bytes data = join(
      words({signature::MagicRequirements, 56, 2, 3, 28, 1, 40}),
      join(first, second));
  std::vector<std::pair<uint32_t, util::Bytes>> entries;
  std::string error;
  REQUIRE(requirements::parseSet(data, entries, error));
  REQUIRE(entries.size() == 2u);
  CHECK_EQ(entries[0].first, 3u);
  CHECK(entries[0].second == first);
  CHECK_EQ(entries[1].first, 1u);
  CHECK(entries[1].second == second);
}

// The writer of a set makes the container that makeSuperBlob() makes with
// the magic of a requirement set.
TEST("a requirement set is written like a SuperBlob") {
  const util::Bytes first = words({0xfade0c00, 12, 1});
  const util::Bytes second = words({0xfade0c00, 16, 1, 0x99});
  const util::Bytes set = requirements::makeSet({{3, first}, {1, second}});
  CHECK(set == signature::makeSuperBlob(
                   signature::MagicRequirements,
                   {{3, first}, {1, second}}));
  CHECK_EQ(util::toHex(requirements::makeSet({})), "fade0c010000000c00000000");
  std::vector<std::pair<uint32_t, util::Bytes>> entries;
  std::string error;
  REQUIRE(requirements::parseSet(set, entries, error));
  REQUIRE(entries.size() == 2u);
  CHECK(entries[1].second == second);
}

// MaxBlobSize is a limit of the SuperBlob reader only.
TEST("a requirement set is not limited to the size of a SuperBlob") {
  util::Bytes data(static_cast<size_t>(signature::MaxBlobSize) + 16);
  util::writeBE32(data.data(), signature::MagicRequirements);
  util::writeBE32(data.data() + 4, static_cast<uint32_t>(data.size()));
  std::vector<std::pair<uint32_t, util::Bytes>> entries;
  std::string error;
  CHECK(requirements::parseSet(data, entries, error));
  CHECK(entries.empty());
}
