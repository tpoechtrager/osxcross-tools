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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_PNG_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_PNG_H

// PNG (second edition of the specification) without another library than
// zlib. The decoder takes every color type and depth, palettes, tRNS and Adam7
// interlacing. It checks the CRC of every chunk, the order of the chunks and
// that the zlib stream has exactly the bytes of the image; nothing may follow
// IEND. The IDAT data may only be somewhat larger than the image, and chunk
// types with the reserved bit are refused.
//
// CgBI files of Apple's iOS tools (a CgBI chunk, deflate data without the zlib
// header, pixels as premultiplied BGRA) are decoded if they have 8 bits, no
// interlacing and the color type 2 or 6; others are refused.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/image/bitmap.h"

namespace image {

enum PngColorType {
  PNG_GRAY = 0,
  PNG_RGB = 2,
  PNG_PALETTE = 3,
  PNG_GRAY_ALPHA = 4,
  PNG_RGBA = 6
};

// The chunks about colors, as they are in the file. color-profile.h says what
// they mean together.
struct PngColor {
  bool hasSrgb = false;
  util::Bytes icc; // decompressed; empty without iCCP
  bool hasGamma = false;
  uint32_t gamma = 0; // times 100000, as in gAMA
  bool hasChroma = false;
  // White, red, green and blue, each x and y, times 100000.
  uint32_t chroma[8] = {};
  bool hasCicp = false;
  uint8_t cicp[4] = {};
};

struct PngImage {
  uint32_t width = 0;
  uint32_t height = 0;
  uint8_t depth = 0; // of the file
  PngColorType colorType = PNG_GRAY;
  bool interlaced = false;
  bool cgbi = false;
  PngColor color;
  // Gray or gray and alpha give 2 channels, the others 4. Samples of less than
  // 8 bits are scaled to 8; 16 bits stay. Without alpha in the file, alpha is
  // the maximum, except for the pixels that tRNS names.
  Bitmap bitmap;
};

// The size that the header of a PNG or CgBI file gives. Nothing else is
// checked, so that a caller can apply limits of its own before decodePng().
bool readPngSize(const uint8_t *data, size_t size, uint32_t &width,
                 uint32_t &height);

// Returns false and sets 'error' for damaged files and for what is not
// supported: images over the limits of bitmap.h, unknown critical chunks, and
// an eXIf or orNT chunk with another orientation than 1.
bool decodePng(const uint8_t *data, size_t size, PngImage &image,
               std::string &error);

enum PngEncodeColor { PNG_ENCODE_PLAIN, PNG_ENCODE_SRGB };

// Writes an 8-bit PNG of a bitmap with straight alpha: gray for 2 channels
// (the alpha must be opaque), RGB for 4 channels if every pixel is opaque, else
// RGBA. A deep bitmap is rounded to 8 bits. PNG_ENCODE_SRGB adds an sRGB chunk.
bool encodePng(const Bitmap &bitmap, PngEncodeColor color, util::Bytes &out,
               std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_PNG_H
