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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_OPS_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_OPS_H

// Operations on the bitmaps of bitmap.h after the color conversion: gray to
// color, scaling down and the premultiplied 8-bit pixels of a catalog. A deep
// bitmap stays deep until the pixels are written.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/image/bitmap.h"

namespace image {

// A sample of 16 bits rounded to the nearest of 8 bits. It undoes the widening
// of 8 bits to 16 (v * 257).
inline uint8_t toSample8(uint16_t value) {
  return static_cast<uint8_t>((value * 255u + 32767) / 65535);
}

// (color * alpha + 127) / 255, as actool premultiplies.
inline uint8_t premultiply(uint8_t color, uint8_t alpha) {
  return static_cast<uint8_t>((color * alpha + 127u) / 255);
}

bool isOpaque(const Bitmap &bitmap);

// Turns gray and alpha into red, green and blue with the gray value, and leaves
// a color bitmap as it is. Fails, without a change, if the color bitmap would
// be over the limits of bitmap.h. scaleDown() and toPremultipliedBgra() take
// gray bitmaps, so this is rarely needed.
bool toColor(Bitmap &bitmap, std::string &error);

// The 8-bit red, green, blue and alpha, with straight alpha, of the
// premultiplied 8-bit pixels of 'bitmap', as actool stores the pixels of the
// files that it derives from an icon. A gray bitmap gives three equal colors.
Bitmap toPremultipliedRoundTrip(const Bitmap &bitmap);

// As scaleDown(), but also to larger sizes, for which the support of the
// cubic is not widened.
bool scaleImage(const Bitmap &in, uint32_t width, uint32_t height, Bitmap &out,
                std::string &error);

// Scales down with the Catmull-Rom cubic (Keys, a = -0.5), whose support is
// widened by the ratio of the sizes, on the premultiplied sample values as they
// are (not in linear light). Pixels outside of the image are those of its
// border. 'out' is deep, with straight alpha; a pixel with alpha 0 has no
// color. Fails if a size is 0 or larger than the input's.
bool scaleDown(const Bitmap &in, uint32_t width, uint32_t height, Bitmap &out,
               std::string &error);

// The premultiplied 8-bit pixels: blue, green, red and alpha (CAR_BGRA8), gray
// copied to the three colors.
util::Bytes toPremultipliedBgra(const Bitmap &bitmap);

// Gray and alpha, premultiplied (CAR_GRAY_ALPHA8). The bitmap must be gray.
util::Bytes toPremultipliedGray(const Bitmap &bitmap);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_OPS_H
