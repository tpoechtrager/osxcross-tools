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

// The expected premultiplied pixels are computed here by hand, the scaled
// images come from scripts/fixtures/scaling.py.

#include "common/formats/image/bitmap-ops.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

using namespace image;

namespace {

Bitmap makeColor(const std::vector<uint8_t> &samples) {
  Bitmap bitmap;
  bitmap.width = static_cast<uint32_t>(samples.size() / 4);
  bitmap.height = 1;
  bitmap.channels = 4;
  bitmap.samples8 = samples;
  return bitmap;
}

} // unnamed namespace

TEST("bitmap-ops: premultiplied pixels at the edges of alpha") {
  const Bitmap bitmap = makeColor({255, 200, 1, 0,   255, 200, 1, 1,
                                   255, 200, 1, 127, 255, 200, 1, 128,
                                   255, 200, 1, 254, 255, 200, 1, 255});
  // (c * a + 127) / 255 in blue, green, red.
  const util::Bytes expected = {0, 0,   0,   0,   0, 1,   1,   1,
                                0, 100, 127, 127, 1, 100, 128, 128,
                                1, 199, 254, 254, 1, 200, 255, 255};
  CHECK(toPremultipliedBgra(bitmap) == expected);
  CHECK(!isOpaque(bitmap));
  CHECK(isOpaque(makeColor({1, 2, 3, 255})));
}

TEST("bitmap-ops: gray pixels and deep samples") {
  Bitmap gray;
  gray.width = 3;
  gray.height = 1;
  gray.channels = 2;
  gray.deep = true;
  // 128.5 of 65535 rounds down to 0, 129 up to 1.
  gray.samples16 = {65535, 128, 40000, 65535, 25700, 32896};
  CHECK(toPremultipliedGray(gray) ==
        util::Bytes({0, 0, 156, 255, 50, 128}));
  CHECK(toPremultipliedBgra(gray) ==
        util::Bytes({0, 0, 0, 0, 156, 156, 156, 255, 50, 50, 50, 128}));

  Bitmap color = gray;
  std::string error;
  CHECK(toColor(color, error));
  CHECK_EQ(int(color.channels), 4);
  CHECK(color.samples16 ==
        std::vector<uint16_t>({65535, 65535, 65535, 128, 40000, 40000, 40000,
                               65535, 25700, 25700, 25700, 32896}));
  CHECK(toPremultipliedBgra(color) == toPremultipliedBgra(gray));
  const uint16_t *samples = color.samples16.data();
  CHECK(toColor(color, error));
  CHECK(color.samples16.data() == samples);
}

TEST("bitmap-ops: gray that is too large as colors stays gray") {
  Bitmap gray;
  gray.width = 8000;
  gray.height = 8000;
  gray.channels = 2;
  gray.deep = true;
  gray.samples16.resize(gray.getSampleCount());
  std::string error;
  CHECK(!toColor(gray, error));
  CHECK_EQ(error, "gray image is too large to be turned into colors");
  CHECK_EQ(int(gray.channels), 2);
}

TEST("bitmap-ops: a pixel whose alpha rounds to 0 has no color") {
  Bitmap in;
  in.width = 64;
  in.height = 64;
  in.channels = 4;
  in.deep = true;
  in.samples16.resize(in.getSampleCount());
  // One red pixel with the smallest alpha in the middle.
  const size_t at = (32 * 64 + 32) * 4;
  in.samples16[at] = 65535;
  in.samples16[at + 3] = 1;
  Bitmap out;
  std::string error;
  CHECK(scaleDown(in, 1, 1, out, error));
  CHECK(out.samples16 == std::vector<uint16_t>(4, 0));
}

TEST("bitmap-ops: every 8-bit sample survives 16 bits") {
  for (unsigned v = 0; v < 256; ++v)
    CHECK_EQ(unsigned(toSample8(static_cast<uint16_t>(v * 257))), v);
}

TEST("bitmap-ops: scaling as the filter of the fixtures") {
  for (const harness::Case &entry : harness::loadCases("scaling")) {
    const std::string text(entry.input.begin(), entry.input.end());
    const size_t line = text.find('\n');
    std::istringstream head(text.substr(0, line));
    Bitmap in;
    unsigned channels = 0;
    uint32_t width = 0, height = 0;
    head >> in.width >> in.height >> channels >> width >> height;
    in.channels = static_cast<uint8_t>(channels);
    in.deep = true;

    for (size_t at = line + 1; at + 1 < entry.input.size(); at += 2)
      in.samples16.push_back(util::readBE16(entry.input.data() + at));

    Bitmap out;
    std::string error;
    CHECK(scaleDown(in, width, height, out, error));
    CHECK_EQ(entry.expected.size(),
             size_t(width) * height * (1 + channels * 2));

    for (size_t i = 0; i < size_t(width) * height; ++i) {
      const uint8_t *expected = entry.expected.data() + i * (1 + channels * 2);
      // The flag says whether the color of the pixel is compared.
      const unsigned first = expected[0] ? 0 : channels - 1;

      for (unsigned c = first; c < channels; ++c) {
        const int value = util::readBE16(expected + 1 + c * 2);

        // The filter computes in float.
        if (std::abs(out.samples16[i * channels + c] - value) > 64)
          FAIL(entry.name + ": pixel " + std::to_string(i) + " channel " +
               std::to_string(c) + " is " +
               std::to_string(out.samples16[i * channels + c]) + ", not " +
               std::to_string(value));
      }
    }
  }
}

TEST("bitmap-ops: scaling keeps a flat color and the same size") {
  Bitmap in = makeColor({});
  in.width = 9;
  in.height = 9;
  for (unsigned i = 0; i < 81; ++i)
    in.samples8.insert(in.samples8.end(), {10, 128, 250, 77});

  Bitmap out;
  std::string error;
  CHECK(scaleDown(in, 4, 4, out, error));
  for (unsigned i = 0; i < 16; ++i) {
    CHECK_EQ(out.samples16[i * 4], 10 * 257);
    CHECK_EQ(out.samples16[i * 4 + 2], 250 * 257);
    CHECK_EQ(out.samples16[i * 4 + 3], 77 * 257);
  }

  CHECK(scaleDown(in, 9, 9, out, error));
  for (size_t i = 0; i < out.getSampleCount(); ++i)
    CHECK_EQ(out.samples16[i], in.get(i));

  CHECK(!scaleDown(in, 10, 9, out, error));
  CHECK_EQ(error, "cannot scale 9x9 to 10x9");
  CHECK(!scaleDown(in, 0, 9, out, error));
}

TEST("bitmap-ops: scaling up keeps a flat color") {
  Bitmap in = makeColor({});
  in.width = 3;
  in.height = 2;
  for (unsigned i = 0; i < 6; ++i)
    in.samples8.insert(in.samples8.end(), {10, 128, 250, 77});

  Bitmap out;
  std::string error;
  CHECK(scaleImage(in, 7, 5, out, error));
  CHECK_EQ(out.getSampleCount(), size_t(7 * 5 * 4));
  for (unsigned i = 0; i < 7 * 5; ++i) {
    CHECK_EQ(out.samples16[i * 4], 10 * 257);
    CHECK_EQ(out.samples16[i * 4 + 3], 77 * 257);
  }
  CHECK(!scaleImage(in, 0, 5, out, error));
}

TEST("bitmap-ops: pixels after premultiplication") {
  Bitmap in = makeColor({});
  in.width = 3;
  in.height = 1;
  // 53 at alpha 128 comes back as 54, and nothing is left of a color without
  // alpha.
  in.samples8 = {53, 255, 0, 128, 53, 255, 0, 255, 53, 255, 7, 0};
  const Bitmap out = toPremultipliedRoundTrip(in);
  const std::vector<uint8_t> expected = {54, 255, 0, 128, 53, 255,
                                         0,  255, 0, 0,   0, 0};
  CHECK(out.samples8 == expected);
}
