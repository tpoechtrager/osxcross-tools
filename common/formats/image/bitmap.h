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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_H

// The decoded pixels that the image decoders, the color conversion and the
// operations of bitmap-ops.h pass to each other, and the limits for images from
// input that is not trusted.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace image {

const uint32_t MaxImageDimension = 32768;
const uint64_t MaxImagePixels = 64000000;
// The bytes of the samples of one bitmap.
const uint64_t MaxImageBytes = 256u << 20;

// Rows from the top without padding. The channels of a pixel are gray and
// alpha, or red, green, blue and alpha. Alpha is straight (not premultiplied).
struct Bitmap {
  uint32_t width = 0;
  uint32_t height = 0;
  uint8_t channels = 0; // 2 or 4
  bool deep = false;    // the samples are in 'samples16'
  std::vector<uint8_t> samples8;
  std::vector<uint16_t> samples16;

  size_t getSampleCount() const {
    return size_t(width) * height * channels;
  }
  // The sample in the range of 16 bits, for both depths.
  uint16_t get(size_t i) const {
    return deep ? samples16[i] : static_cast<uint16_t>(samples8[i] * 257);
  }
};

// True if the image and its samples are within the limits above.
bool isImageSizeAllowed(uint32_t width, uint32_t height, unsigned channels,
                        bool deep);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_BITMAP_H
