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

#include "signature/blob.h"

#include <cstdlib>

#include "test-framework/test.h"

namespace {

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
  const util::Bytes requirements = signature::makeBlob(
      signature::MagicRequirements, util::Bytes(4, 0));
  CHECK_EQ(util::toHex(requirements), "fade0c010000000c00000000");
  const util::Bytes wrapper =
      signature::makeBlob(signature::MagicBlobWrapper, util::Bytes());

  const util::Bytes super = signature::makeSuperBlob(
      signature::MagicEmbeddedSignature,
      {{signature::SlotRequirements, requirements},
       {signature::SlotSignature, wrapper}});

  // magic, length, count, then (slot, offset) for each blob.
  CHECK_EQ(util::toHex(super), "fade0cc0" "00000030" "00000002"
                               "00000002" "0000001c"
                               "00010000" "00000028"
                               "fade0c01" "0000000c" "00000000"
                               "fade0b01" "00000008");

  // Room after the SuperBlob does not matter.
  util::Bytes padded = super;
  padded.resize(100, 0);
  std::vector<signature::BlobEntry> entries;
  std::string error;
  REQUIRE(signature::parseSuperBlob(padded.data(), padded.size(),
                                    signature::MagicEmbeddedSignature,
                                    entries, error));
  REQUIRE(entries.size() == 2);
  CHECK_EQ(entries[0].slot, signature::SlotRequirements);
  CHECK(entries[0].blob == requirements);
  CHECK(signature::findBlob(entries, signature::SlotSignature)->blob ==
        wrapper);
  CHECK(signature::findBlob(entries, signature::SlotEntitlements) == nullptr);
  CHECK_EQ(signature::getBlobMagic(wrapper), signature::MagicBlobWrapper);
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
    std::vector<signature::BlobEntry> entries;
    std::string error;
    CHECK(!signature::parseSuperBlob(data.data(), data.size(),
                                     signature::MagicEmbeddedSignature,
                                     entries, error));
    CHECK_EQ(error, c.error);
  }
}

// What parseSuperBlob() accepts, as it is today: the length field may be
// smaller than the buffer, a blob in the payload needs at least 8 bytes and
// must not start in the index, and all blobs together must fit into the
// payload. The messages are those of the reader.
TEST("what a SuperBlob may look like") {
  const uint32_t magic = signature::MagicEmbeddedSignature;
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
    std::vector<signature::BlobEntry> entries;
    std::string error;
    CHECK_EQ(signature::parseSuperBlob(c.data.data(), c.data.size(), magic,
                                       entries, error),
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
  signature::BlobEntry old;
  old.slot = 9;
  old.blob = util::Bytes(3, 1);
  std::vector<signature::BlobEntry> entries(1, old);
  std::string error;
  const util::Bytes bad = words({signature::MagicEmbeddedSignature, 13, 0});
  CHECK(!signature::parseSuperBlob(bad.data(), bad.size(),
                                   signature::MagicEmbeddedSignature, entries,
                                   error));
  REQUIRE(entries.size() == 1u);
  CHECK_EQ(entries[0].slot, 9u);

  // A good read replaces them, and the error is not touched.
  const util::Bytes good = words({signature::MagicEmbeddedSignature, 12, 0});
  error = "unchanged";
  CHECK(signature::parseSuperBlob(good.data(), good.size(),
                                  signature::MagicEmbeddedSignature, entries,
                                  error));
  CHECK(entries.empty());
  CHECK_EQ(error, "unchanged");
}

// The largest length that the reader accepts is MaxBlobSize. A buffer of
// that size is allocated, but its pages stay untouched.
TEST("the largest declared size of a SuperBlob") {
  const size_t size = static_cast<size_t>(signature::MaxBlobSize) + 16;
  uint8_t *data = static_cast<uint8_t *>(calloc(size, 1));

  if (!data)
    SKIP("no memory for a buffer of 256 MiB");

  const uint32_t magic = signature::MagicEmbeddedSignature;
  util::writeBE32(data, magic);
  util::writeBE32(data + 4, signature::MaxBlobSize);
  std::vector<signature::BlobEntry> entries;
  std::string error;
  const bool atLimit =
      signature::parseSuperBlob(data, size, magic, entries, error);
  util::writeBE32(data + 4, signature::MaxBlobSize + 1);
  const bool beyond =
      signature::parseSuperBlob(data, size, magic, entries, error);
  free(data);
  CHECK(atLimit);
  CHECK(!beyond);
  CHECK_EQ(error, InvalidLength);
}
