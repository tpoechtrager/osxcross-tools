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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_COLOR_PROFILE_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_COLOR_PROFILE_H

// What the colors of a decoded image mean, and their conversion to sRGB.
//
// Recognized are ICC profiles with a matrix and tone curves (RGB) or one tone
// curve (gray), the PNG chunks cICP (sRGB and Display P3 only), sRGB, gAMA and
// cHRM. LUT profiles, CMYK and other curve types are an error. The conversion
// is relative colorimetric: colors outside of sRGB are clipped.
//
// Gray stays gray with the values of a gamma 2.2 curve. actool copies such
// values to red, green and blue, so a caller that stores gray as RGB copies
// them too (grayToRgba in bitmap-ops.h).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/image/bitmap.h"
#include "common/formats/image/png.h"

namespace image {

// A tone curve from the samples of an image to linear light, both 0 to 1.
struct ToneCurve {
  enum Type { SRGB, GAMMA, TABLE, PARAMETRIC };

  Type type = SRGB;
  double gamma = 1;          // of GAMMA: linear = value^gamma
  std::vector<double> table; // of TABLE, at least 2 entries from 0 to 1
  unsigned function = 0;     // of PARAMETRIC, 0 to 4 as in ICC 'para'
  double parameters[7] = {}; // g, a, b, c, d, e, f

  double toLinear(double value) const;
};

enum ColorKind {
  COLOR_SRGB,       // RGB that needs no conversion
  COLOR_DISPLAY_P3, // the primaries of Display P3 with the sRGB curve
  COLOR_GRAY_22,    // gray that needs no conversion
  COLOR_OTHER       // RGB or gray that is converted
};

struct ColorProfile {
  ColorKind kind = COLOR_SRGB;
  bool gray = false;
  std::string source; // for messages, such as "ICC profile"
  ToneCurve curves[3]; // of gray only the first
  // Linear RGB to CIE XYZ, adapted to D50. Not used for gray.
  double toXyz[3][3] = {};
};

// Returns false and sets 'error' for damaged and for unsupported profiles.
// Profiles need the version 2 or 4 and a class of monitors, scanners, color
// spaces or printers. Tags must be aligned, outside of the header and the tag
// table, have different names and only share data as a whole.
bool parseIccProfile(const uint8_t *data, size_t size, ColorProfile &profile,
                     std::string &error);

// The profile of a PNG with the colors 'color', which is gray for the color
// types 0 and 4. The first of cICP, iCCP, sRGB, and gAMA with cHRM counts, as
// in the PNG specification. A gAMA of 45455 (within 50) means sRGB values, and
// so does a missing gAMA.
bool getPngColorProfile(const PngColor &color, bool gray,
                        ColorProfile &profile, std::string &error);

enum ColorTarget {
  TARGET_SRGB,
  TARGET_KEEP_P3 // Display P3 samples stay as they are, the rest is as above
};

enum ColorOutput { OUTPUT_SRGB, OUTPUT_DISPLAY_P3, OUTPUT_GRAY_22 };

// Converts 'bitmap' from 'profile' in place. 'converted' says whether samples
// had to be changed; the bitmap is then deep, else it is left as it is. Fails,
// without a change, if the profile and the channels do not agree about gray.
bool convertColors(Bitmap &bitmap, const ColorProfile &profile,
                   ColorTarget target, ColorOutput &output, bool &converted,
                   std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_COLOR_PROFILE_H
