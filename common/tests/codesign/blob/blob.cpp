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

#include "common/codesign/blob/blob.h"

#include <cstdlib>

#include "test-framework/test.h"

namespace {

// The types of the entries are the slots of a signature there; the
// container does not know them.
const uint32_t TypeSecond = 2;
const uint32_t TypeLast = 0x10000;
const uint32_t TypeMissing = 5;

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

// The 32-bit words as big-endian bytes.
util::Bytes words(const std::vector<uint32_t> &values) {
  util::Bytes bytes;

  for (uint32_t value : values)
    util::appendBE32(bytes, value);

  return bytes;
}

const char *const NotASuperBlob = "the code signature is not a SuperBlob";
const char *const InvalidLength =
    "the SuperBlob of the code signature has an invalid length";

} // unnamed namespace

TEST("a SuperBlob and its index") {
  const util::Bytes requirements = blob::make(
      blob::MagicRequirements, util::Bytes(4, 0));
  CHECK_EQ(util::toHex(requirements), "fade0c010000000c00000000");
  const util::Bytes wrapper =
      blob::make(blob::MagicBlobWrapper, util::Bytes());

  const util::Bytes super = blob::makeSuperBlob(
      blob::MagicEmbeddedSignature,
      {{TypeSecond, requirements},
       {TypeLast, wrapper}});

  // magic, length, count, then (slot, offset) for each blob.
  CHECK_EQ(util::toHex(super), "fade0cc0" "00000030" "00000002"
                               "00000002" "0000001c"
                               "00010000" "00000028"
                               "fade0c01" "0000000c" "00000000"
                               "fade0b01" "00000008");

  // Room after the SuperBlob does not matter.
  util::Bytes padded = super;
  padded.resize(100, 0);
  std::vector<blob::Entry> entries;
  std::string error;
  REQUIRE(blob::parseSuperBlob(padded.data(), padded.size(),
                               blob::MagicEmbeddedSignature,
                               blob::SuperBlobProfile, entries, error));
  REQUIRE(entries.size() == 2);
  CHECK_EQ(entries[0].type, TypeSecond);
  CHECK(entries[0].payload == requirements);
  CHECK(blob::find(entries, TypeLast)->payload ==
        wrapper);
  CHECK(blob::find(entries, TypeMissing) == nullptr);
  CHECK_EQ(blob::getMagic(wrapper), blob::MagicBlobWrapper);
}

TEST("damaged SuperBlobs") {
  struct Case {
    const char *name;
    const char *hex;
    const char *error;
  };

  const Case cases[] = {
      {"other magic", "fade0cc10000000c00000000",
       "the code signature is not a SuperBlob"},
      {"too long", "fade0cc00000ffff00000000",
       "the SuperBlob of the code signature has an invalid length"},
      {"too many", "fade0cc00000000c00000001",
       "the SuperBlob of the code signature has an invalid length"},
      {"offset outside", "fade0cc000000014000000010000000200000100",
       "blob 0 is outside of the SuperBlob"},
      {"two indexes into the same short payload",
       "fade0cc00000002400000002000000020000001c000000030000001c"
       "fade0c0100000008",
       "blob 1 has an invalid length"},
      {"blob too long",
       "fade0cc00000001c0000000100000002" "00000014" "fade0c01000000ff",
       "blob 0 has an invalid length"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const util::Bytes data = hex(c.hex);
    std::vector<blob::Entry> entries;
    std::string error;
    CHECK(!blob::parseSuperBlob(data.data(), data.size(),
                                blob::MagicEmbeddedSignature,
                                blob::SuperBlobProfile, entries, error));
    CHECK_EQ(error, c.error);
  }
}

// What parseSuperBlob() accepts, as it is today: the length field may be
// smaller than the buffer, a blob in the payload needs at least 8 bytes and
// must not start in the index, and all blobs together must fit into the
// payload. The messages are those of the reader.
TEST("what a SuperBlob may look like") {
  const uint32_t magic = blob::MagicEmbeddedSignature;
  struct Case {
    const char *name;
    util::Bytes data;
    bool ok;
    const char *error;
    size_t count;
  };
  // A blob of 8 bytes: magic and length.
  const std::vector<uint32_t> small = {0xfade0c01, 8};
  auto join = [](util::Bytes a, const util::Bytes &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };

  const Case cases[] = {
      {"no entries", words({magic, 12, 0}), true, "", 0},
      {"one blob of 8 bytes",
       join(words({magic, 28, 1, 0, 20}), words(small)), true, "", 1},
      {"room after the SuperBlob",
       join(join(words({magic, 28, 1, 0, 20}), words(small)), util::Bytes(100)),
       true, "", 1},
      {"the length field is smaller than the buffer",
       join(words({magic, 12, 0}), util::Bytes(8)), true, "", 0},
      {"two blobs one after the other",
       join(words({magic, 44, 2, 0, 28, 5, 36}),
            join(words({0xfade0c01, 8}), words({0xfade7171, 8}))),
       true, "", 2},
      {"the same slot twice",
       join(words({magic, 44, 2, 5, 28, 5, 36}),
            join(words({0xfade0c01, 8}), words({0xfade7171, 8}))),
       true, "", 2},
      {"the magic of a blob is not checked",
       join(words({magic, 28, 1, 0, 20}), words({0x11223344, 8})), true, "", 1},

      {"shorter than the header", words({magic, 12}), false, NotASuperBlob, 0},
      {"empty", util::Bytes(), false, NotASuperBlob, 0},
      {"another magic", words({0xfade0cc1, 12, 0}), false, NotASuperBlob, 0},
      {"length 8", words({magic, 8, 0}), false, InvalidLength, 0},
      {"length 11", join(words({magic, 11, 0}), util::Bytes(4)), false,
       InvalidLength, 0},
      {"length beyond the buffer", words({magic, 13, 0}), false, InvalidLength,
       0},
      {"more entries than the index has room for",
       join(words({magic, 20, 2, 0, 20}), util::Bytes(4)), false, InvalidLength,
       0},
      {"an offset in the index",
       join(words({magic, 28, 1, 0, 12}), words(small)), false,
       "blob 0 is outside of the SuperBlob", 0},
      {"an offset before the payload",
       join(words({magic, 29, 1, 0, 19}), join(util::Bytes(1), words(small))),
       false, "blob 0 is outside of the SuperBlob", 0},
      {"an offset less than 8 bytes before the end",
       join(words({magic, 28, 1, 0, 21}), words(small)), false,
       "blob 0 is outside of the SuperBlob", 0},
      {"a blob of 7 bytes",
       join(words({magic, 28, 1, 0, 20}), words({0xfade0c01, 7})), false,
       "blob 0 has an invalid length", 0},
      {"a blob that ends after the SuperBlob",
       join(words({magic, 28, 1, 0, 20}), words({0xfade0c01, 9})), false,
       "blob 0 has an invalid length", 0},
      {"the second blob is invalid",
       join(words({magic, 44, 2, 0, 28, 5, 36}),
            join(words({0xfade0c01, 8}), words({0xfade7171, 9}))),
       false, "blob 1 has an invalid length", 0},
      {"the blobs together are larger than the payload",
       join(words({magic, 40, 2, 0, 28, 5, 28}),
            words({0xfade0c01, 12, 0})),
       false, "blob 1 has an invalid length", 0},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    std::vector<blob::Entry> entries;
    std::string error;
    CHECK_EQ(blob::parseSuperBlob(c.data.data(), c.data.size(), magic,
                                  blob::SuperBlobProfile, entries, error),
             c.ok);

    if (c.ok) {
      CHECK_EQ(entries.size(), c.count);
    } else {
      CHECK_EQ(error, c.error);
      CHECK(entries.empty());
    }
  }
}

TEST("a failed SuperBlob read leaves the entries as they were") {
  blob::Entry old;
  old.type = 9;
  old.payload = util::Bytes(3, 1);
  std::vector<blob::Entry> entries(1, old);
  std::string error;
  const util::Bytes bad = words({blob::MagicEmbeddedSignature, 13, 0});
  CHECK(!blob::parseSuperBlob(bad.data(), bad.size(),
                              blob::MagicEmbeddedSignature,
                              blob::SuperBlobProfile, entries, error));
  REQUIRE(entries.size() == 1u);
  CHECK_EQ(entries[0].type, 9u);

  // A good read replaces them, and the error is not touched.
  const util::Bytes good = words({blob::MagicEmbeddedSignature, 12, 0});
  error = "unchanged";
  CHECK(blob::parseSuperBlob(good.data(), good.size(),
                             blob::MagicEmbeddedSignature,
                             blob::SuperBlobProfile, entries, error));
  CHECK(entries.empty());
  CHECK_EQ(error, "unchanged");
}

// The largest length that the reader accepts is 256 MiB (blob::MaxBlobSize).
// The number is spelled out here, so that a changed constant fails the test.
// A buffer of that size is allocated, but its pages stay untouched.
TEST("the largest declared size of a SuperBlob") {
  const uint32_t limit = 0x10000000;
  const size_t size = static_cast<size_t>(limit) + 16;
  uint8_t *data = static_cast<uint8_t *>(calloc(size, 1));

  if (!data)
    SKIP("no memory for a buffer of 256 MiB");

  const uint32_t magic = blob::MagicEmbeddedSignature;
  util::writeBE32(data, magic);
  util::writeBE32(data + 4, limit);
  std::vector<blob::Entry> entries;
  std::string error;
  const bool atLimit = blob::parseSuperBlob(
      data, size, magic, blob::SuperBlobProfile, entries, error);
  util::writeBE32(data + 4, limit + 1);
  const bool beyond = blob::parseSuperBlob(
      data, size, magic, blob::SuperBlobProfile, entries, error);
  free(data);
  CHECK(atLimit);
  CHECK(!beyond);
  CHECK_EQ(error, InvalidLength);
}

// Each field of a profile on its own, with the other fields as lenient as
// they can be. The data is parsed with the field set and cleared.
TEST("each check of a profile") {
  const uint32_t magic = blob::MagicRequirements;
  const std::vector<uint32_t> small = {0xfade0c00, 8};
  const std::vector<uint32_t> twelve = {0xfade0c00, 12, 1};
  auto join = [](util::Bytes a, const util::Bytes &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };
  // {exactLength, maxLength, minBlobLength, allowOffsetInIndex, boundTotal}
  const blob::Profile lenient = {false, 0, 0, true, false};
  struct Case {
    const char *name;
    util::Bytes data;
    blob::Profile strict; // lenient with one check switched on
    bool lenientOk;
    bool strictOk;
  };

  blob::Profile exact = lenient;
  exact.exactLength = true;
  blob::Profile max = lenient;
  max.maxLength = 20;
  blob::Profile minimum = lenient;
  minimum.minBlobLength = 12;
  blob::Profile index = lenient;
  index.allowOffsetInIndex = false;
  blob::Profile total = lenient;
  total.boundTotal = true;

  const Case cases[] = {
      {"a length field smaller than the buffer",
       join(words({magic, 12, 0}), util::Bytes(4)), exact, true, false},
      {"a length field equal to the buffer", words({magic, 12, 0}), exact,
       true, true},
      {"a length of 28 with a limit of 20",
       join(words({magic, 28, 1, 0, 20}), words(small)), max, true, false},
      {"a length of 20 with a limit of 20",
       words({magic, 20, 1, 0, 20}), max, false, false},
      {"a blob of 8 bytes where 12 are the least",
       join(words({magic, 28, 1, 0, 20}), words(small)), minimum, true,
       false},
      {"a blob of 12 bytes where 12 are the least",
       join(words({magic, 32, 1, 0, 20}), words(twelve)), minimum, true,
       true},
      {"an offset in the index",
       join(words({magic, 28, 1, 0, 12}), words(small)), index, true, false},
      {"the first offset behind the index",
       join(words({magic, 28, 1, 0, 20}), words(small)), index, true, true},
      {"two entries with the same blob",
       join(words({magic, 60, 2, 0, 28, 1, 28}),
            join(words({0xfade0c00, 32}), util::Bytes(24))),
       total, true, false},
      {"two entries with blobs that fill the payload",
       join(words({magic, 44, 2, 0, 28, 1, 36}),
            join(words(small), words(small))),
       total, true, true},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    std::vector<blob::Entry> entries;
    std::string error;
    CHECK_EQ(blob::parseSuperBlob(c.data.data(), c.data.size(), magic,
                                  lenient, entries, error),
             c.lenientOk);
    CHECK_EQ(blob::parseSuperBlob(c.data.data(), c.data.size(), magic,
                                  c.strict, entries, error),
             c.strictOk);
  }
}

// The two profiles of the users, on data that tells them apart.
TEST("the profiles of a SuperBlob and of a requirement set") {
  const uint32_t magic = blob::MagicRequirements;
  auto join = [](util::Bytes a, const util::Bytes &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };
  const util::Bytes shortBlob = join(words({magic, 28, 1, 0, 20}),
                                     words({0xfade0c00, 8}));
  const util::Bytes room = join(words({magic, 12, 0}), util::Bytes(8));
  const util::Bytes inIndex = join(words({magic, 32, 1, 0, 12}),
                                   words({0xfade0c00, 12, 1}));
  const util::Bytes shared = join(words({magic, 40, 2, 0, 28, 1, 28}),
                                  words({0xfade0c00, 12, 1}));
  const util::Bytes good = words({magic, 12, 0});
  const struct {
    const char *name;
    const util::Bytes *data;
    bool superBlob;
    bool requirementSet;
  } cases[] = {
      {"nothing in it", &good, true, true},
      {"a blob of 8 bytes", &shortBlob, true, false},
      {"room after the length", &room, true, false},
      {"an offset in the index", &inIndex, false, true},
      {"one blob twice", &shared, false, true},
  };

  for (const auto &c : cases) {
    ut::Context context(c.name);
    std::vector<blob::Entry> entries;
    std::string error;
    CHECK_EQ(blob::parseSuperBlob(c.data->data(), c.data->size(), magic,
                                  blob::SuperBlobProfile, entries, error),
             c.superBlob);
    CHECK_EQ(blob::parseSuperBlob(c.data->data(), c.data->size(), magic,
                                  blob::RequirementSetProfile, entries,
                                  error),
             c.requirementSet);
  }

  // The encoding is the same for both: a set written with the writer is a
  // SuperBlob of the requirements magic that both profiles read.
  const util::Bytes twelve = words({0xfade0c00, 12, 1});
  const util::Bytes set =
      blob::makeSuperBlob(magic, {{3, twelve}, {1, twelve}});
  std::vector<blob::Entry> entries;
  std::string error;
  CHECK(blob::parseSuperBlob(set.data(), set.size(), magic,
                             blob::SuperBlobProfile, entries, error));
  CHECK_EQ(entries.size(), 2u);
  CHECK(blob::parseSuperBlob(set.data(), set.size(), magic,
                             blob::RequirementSetProfile, entries, error));
  CHECK_EQ(entries.size(), 2u);
  CHECK_EQ(util::toHex(blob::makeSuperBlob(magic, {})),
           "fade0c010000000c00000000");
}
