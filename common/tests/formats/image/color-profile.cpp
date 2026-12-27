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

// The files and the expected colors come from scripts/fixtures/
// colorprofile.py, which computes them from chromaticities and curves.

#include "common/formats/image/color-profile.h"

#include <cmath>
#include <cstdlib>
#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/image/png.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

using namespace image;

namespace {

// The profiles round their numbers to 16.16 fixed point and tables to 16
// bits; 64 of 65535 is a quarter of a step of 8 bits. Near black the slope of
// the sRGB curve makes small errors of the matrix large, so samples within
// 0.0002 in linear light agree too.
const int Tolerance = 64;
const double LinearTolerance = 0.0002;

// The sRGB curve, written here so that the check does not depend on the code
// under test.
double srgbToLinear(double value) {
  return value <= 0.04045 ? value / 12.92
                          : std::pow((value + 0.055) / 1.055, 2.4);
}

bool isClose(int a, int b) {
  return std::abs(a - b) <= Tolerance ||
         std::fabs(srgbToLinear(a / 65535.0) - srgbToLinear(b / 65535.0)) <=
             LinearTolerance;
}

void checkCase(const harness::Case &entry) {
  PngImage png;
  std::string error;
  if (!decodePng(entry.input.data(), entry.input.size(), png, error))
    FAIL(entry.name + ": " + error);

  ColorProfile profile;
  Bitmap out = png.bitmap;
  ColorOutput output = OUTPUT_SRGB;
  bool converted = false;
  const bool gray = png.bitmap.channels == 2;
  const bool ok =
      getPngColorProfile(png.color, gray, profile, error) &&
      convertColors(out, profile, TARGET_SRGB, output, converted, error);

  if (ok != entry.ok)
    FAIL(entry.name + ": " + (ok ? "was converted" : error));

  if (!entry.ok) {
    if (error.find(entry.format) == std::string::npos)
      FAIL(entry.name + ": " + error);
    return;
  }

  const std::string head = std::to_string(profile.kind) + " " +
                           std::to_string(output) + " " +
                           std::to_string(converted) + "\n";
  const std::string expected(entry.expected.begin(), entry.expected.end());

  if (expected.compare(0, head.size(), head) != 0)
    FAIL(entry.name + ": kind, output, converted are " + head);
  if (expected.size() != head.size() + out.getSampleCount() * 2)
    FAIL(entry.name + ": wrong size");

  for (size_t i = 0; i < out.getSampleCount(); ++i) {
    const int value =
        util::readBE16(entry.expected.data() + head.size() + i * 2);
    const bool alpha = i % out.channels == out.channels - 1u;

    if (converted && !alpha ? !isClose(out.get(i), value)
                            : out.get(i) != value)
      FAIL(entry.name + ": sample " + std::to_string(i) + " is " +
           std::to_string(out.get(i)) + ", not " + std::to_string(value));
  }

  if (profile.kind == COLOR_DISPLAY_P3) {
    out = png.bitmap;
    CHECK(convertColors(out, profile, TARGET_KEEP_P3, output, converted,
                        error));
    CHECK_EQ(output, OUTPUT_DISPLAY_P3);
    CHECK(!converted);
    CHECK(out.samples16 == png.bitmap.samples16);
  }
}

} // unnamed namespace

TEST("color-profile: the cases of the fixtures") {
  for (const harness::Case &entry : harness::loadCases("colorprofile"))
    checkCase(entry);
}

TEST("color-profile: the curve of 8-bit samples and alpha") {
  // Gamma 1.8 of the value 128: (128/255)^1.8 = 0.28889, to 2.2: 0.56894.
  ColorProfile profile;
  profile.kind = COLOR_OTHER;
  profile.gray = true;
  profile.curves[0].type = ToneCurve::GAMMA;
  profile.curves[0].gamma = 1.8;
  Bitmap bitmap;
  bitmap.width = 6;
  bitmap.height = 1;
  bitmap.channels = 2;
  bitmap.samples8 = {128, 0,   128, 1,   128, 127,
                     128, 128, 128, 254, 128, 255};
  ColorOutput output;
  bool converted;
  std::string error;
  CHECK(convertColors(bitmap, profile, TARGET_SRGB, output, converted, error));
  CHECK(bitmap.deep);
  const uint16_t alphas[] = {0, 257, 32639, 32896, 65278, 65535};

  for (unsigned i = 0; i < 6; ++i) {
    CHECK(std::abs(bitmap.samples16[i * 2] - 37288) <= 1);
    CHECK_EQ(bitmap.samples16[i * 2 + 1], alphas[i]);
  }

  profile.gray = false;
  CHECK(!convertColors(bitmap, profile, TARGET_SRGB, output, converted, error));
}

TEST("color-profile: an image that needs no conversion is not copied") {
  Bitmap bitmap;
  bitmap.width = 2;
  bitmap.height = 1;
  bitmap.channels = 4;
  bitmap.samples8 = {1, 2, 3, 4, 5, 6, 7, 8};
  const uint8_t *samples = bitmap.samples8.data();
  ColorOutput output;
  bool converted = true;
  std::string error;
  CHECK(convertColors(bitmap, ColorProfile(), TARGET_SRGB, output, converted,
                      error));
  CHECK(!converted);
  CHECK(bitmap.samples8.data() == samples);
}
