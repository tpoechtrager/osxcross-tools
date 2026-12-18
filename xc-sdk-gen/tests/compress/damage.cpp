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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/
#include <algorithm>

#include "compress/adc.h"
#include "compress/bzip2.h"
#include "compress/inflate.h"
#include "compress/xz.h"
#include "harness/fixtures.h"
#include "test-framework/test.h"

// The decoders are given what the fixtures hold, cut at every place and with
// every byte changed. They must never read or write outside of their buffers
// (the sanitizers tell), always give a reason when they fail, and never
// produce something else than the original when they succeed: all four
// formats have checks, except ADC, which has none, so there only the
// absence of crashes is tested.

namespace {

typedef std::vector<uint8_t> Bytes;

const uint8_t Changes[] = {0x01, 0x10, 0x80, 0xff};

// The cases that decode and are small enough to try every damage.
std::vector<harness::Case> smallCases(const std::string &directory,
                                      size_t limit, size_t atLeast) {
  std::vector<harness::Case> all = harness::loadCases(directory);
  std::vector<harness::Case> small;

  for (const harness::Case &entry : all) {
    if (entry.ok && !entry.expected.empty() && entry.input.size() <= limit)
      small.push_back(entry);
  }

  REQUIRE(small.size() >= atLeast);
  return small;
}

} // unnamed namespace

TEST("bzip2: every prefix fails and a changed byte is found or harmless") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("bzip2", 700, 5)) {
    ut::Context context(entry.name);

    for (size_t length = 0; length < entry.input.size(); length++) {
      Bytes output;
      std::string error;
      // The bytes after the last stream are ignored, so a prefix that ends
      // after a whole stream decodes (concatenated streams): the output is
      // then a part of the whole.
      bool ok = compress::decodeBzip2(entry.input.data(), length, output,
                                      1 << 20, error);

      if (ok)
        CHECK(output.size() <= entry.expected.size());
      else
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        Bytes output;
        std::string error;
        bool ok = compress::decodeBzip2(input.data(), input.size(), output,
                                        1 << 20, error);

        if (ok)
          CHECK(output == entry.expected);
        else
          CHECK(!error.empty());

        tried++;
      }
    }
  }

  CHECK(tried > 5000);
}

TEST("bzip2: the damage that the bit-level checks name") {
  // The first stream of a case, with the bits that are checked by name:
  // the randomized flag of the block (bit 112 of the stream: after "BZh9",
  // the 48-bit block magic and the 32-bit block CRC).
  for (const harness::Case &entry : smallCases("bzip2", 200, 1)) {
    if (entry.input.size() < 40 || entry.input[0] != 'B')
      continue;

    ut::Context context(entry.name);
    Bytes input = entry.input;
    input[14] |= 0x80;
    Bytes output;
    std::string error;
    CHECK(!compress::decodeBzip2(input.data(), input.size(), output, 1 << 20,
                                 error));
    CHECK_CONTAINS(error, "randomized");
    return;
  }

  FAIL("no case");
}

TEST("bzip2 into a buffer: a buffer that is too small") {
  for (const harness::Case &entry : smallCases("bzip2", 5000, 3)) {
    if (entry.expected.size() < 10)
      continue;

    ut::Context context(entry.name);
    Bytes output(entry.expected.size() - 1);
    size_t size = 0;
    std::string error;
    CHECK(!compress::decodeBzip2(entry.input.data(), entry.input.size(),
                                 output.data(), output.size(), size, error));
    CHECK_CONTAINS(error, "too large");
    CHECK(size <= output.size());
  }
}

TEST("adc: every prefix and every changed byte is handled") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("adc", 400, 3)) {
    ut::Context context(entry.name);
    Bytes output(entry.expected.size() + 64);

    for (size_t length = 0; length < entry.input.size(); length++) {
      size_t size = 0;
      std::string error;
      bool ok = compress::decodeAdc(entry.input.data(), length, output.data(),
                                    output.size(), size, error);
      CHECK(size <= output.size());

      if (!ok)
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        size_t size = 0;
        std::string error;
        bool ok = compress::decodeAdc(input.data(), input.size(),
                                      output.data(), output.size(), size,
                                      error);
        CHECK(size <= output.size());

        if (!ok)
          CHECK(!error.empty());

        tried++;
      }
    }

    // An output buffer that is too small.
    size_t size = 0;
    std::string error;
    Bytes tiny(entry.expected.size() / 2);
    CHECK(!compress::decodeAdc(entry.input.data(), entry.input.size(),
                               tiny.data(), tiny.size(), size, error));
    CHECK(size <= tiny.size());
  }

  CHECK(tried > 1000);
}

TEST("xz: every prefix fails and a changed byte is found or harmless") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("xz", 300, 3)) {
    ut::Context context(entry.name);
    Bytes output(entry.expected.size() + 16);

    for (size_t length = 0; length < entry.input.size(); length++) {
      size_t size = 0;
      std::string error;
      bool ok = compress::decodeXz(entry.input.data(), length, output.data(),
                                   output.size(), size, error);

      if (ok)
        CHECK(size <= entry.expected.size());
      else
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        size_t size = 0;
        std::string error;
        bool ok = compress::decodeXz(input.data(), input.size(),
                                     output.data(), output.size(), size,
                                     error);

        // A stream without a check (like those of Xcode) can decode to
        // something else when the data is changed; with a check it cannot.
        if (!ok)
          CHECK(!error.empty());

        CHECK(size <= output.size());
        tried++;
      }
    }

    // Into a vector, with a limit.
    Bytes vector;
    std::string error;
    CHECK(!compress::decodeXz(entry.input.data(), entry.input.size(), vector,
                              entry.expected.size() - 1, error));
    CHECK_CONTAINS(error, "too large");
  }

  CHECK(tried > 1000);
}

// The CRCs of a stream are in places that can be found: the CRC of the first
// block after "BZh9" and its 48-bit magic (bits 80 to 111), and the CRC of
// the stream after the 48-bit end magic 0x177245385090.
TEST("bzip2: a changed CRC of a block or of the stream is found") {
  size_t blocks = 0, streams = 0;

  for (const harness::Case &entry : smallCases("bzip2", 400, 1)) {
    if (entry.input.size() < 30 || entry.input[0] != 'B' ||
        entry.input[1] != 'Z' || entry.expected.empty() ||
        entry.expected.size() > (1u << 17))
      continue;

    ut::Context context(entry.name);

    // The CRC of the first block: every bit of it.
    for (size_t bit = 80; bit < 112; bit++) {
      Bytes input = entry.input;
      input[bit / 8] ^= static_cast<uint8_t>(0x80 >> (bit % 8));
      Bytes output;
      std::string error;
      CHECK(!compress::decodeBzip2(input.data(), input.size(), output,
                                   1 << 24, error));
      CHECK_CONTAINS(error, "checksum");
      blocks++;
    }

    // The end magic, searched from the end at every bit position.
    const size_t bits = entry.input.size() * 8;
    size_t magicAt = 0;

    for (size_t at = bits - 80; at + 48 <= bits && at < bits; at++) {
      uint64_t value = 0;

      for (size_t k = 0; k < 48; k++) {
        const size_t bit = at + k;
        value = (value << 1) | ((entry.input[bit / 8] >> (7 - bit % 8)) & 1);
      }

      if (value == 0x177245385090ull) {
        magicAt = at;
        break;
      }
    }

    // Only a stream of one block has the magic in the last bytes.
    if (magicAt == 0)
      continue;

    for (size_t bit = magicAt + 48; bit < magicAt + 80; bit++) {
      Bytes input = entry.input;
      input[bit / 8] ^= static_cast<uint8_t>(0x80 >> (bit % 8));
      Bytes output;
      std::string error;
      CHECK(!compress::decodeBzip2(input.data(), input.size(), output,
                                   1 << 24, error));
      CHECK_CONTAINS(error, "checksum");
      streams++;
    }
  }

  CHECK(blocks >= 32);
  CHECK(streams >= 32);
}
