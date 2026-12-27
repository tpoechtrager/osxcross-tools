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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/decode.h"

#include <cstring>

namespace compile {
namespace {

void refuse(Context &context, const resources::CatalogSet &set,
            const std::string &what, const std::string &error) {
  context.unsupported(set, what + " cannot be read: " + error + ".");
}

} // unnamed namespace

bool isPng(const util::Bytes &data) {
  return data.size() >= 8 && !std::memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8);
}

// The name of the file in a rendition, cut to what fits at a character.
std::string getRenditionName(const std::string &filename) {
  size_t length = filename.size();
  if (length > image::MaxCarRenditionName) {
    length = image::MaxCarRenditionName;
    while (length && (filename[length] & 0xc0) == 0x80)
      --length;
  }
  return filename.substr(0, length);
}

bool decodeSetPng(Context &context, const resources::CatalogSet &set,
                  const resources::CatalogEntry &entry,
                  const util::Bytes &data, const std::string &what,
                  image::PngImage &png, image::ColorProfile &profile) {
  // An image over the limits of one image is left to the decoder.
  uint32_t width = 0, height = 0;
  if (image::readPngSize(data.data(), data.size(), width, height) &&
      image::isImageSizeAllowed(width, height, 4, false) &&
      !context.countPixels(set, entry, width, height))
    return false;

  std::string error;
  bool decoded = image::decodePng(data.data(), data.size(), png, error);
  if (decoded) {
    const bool gray = png.colorType == image::PNG_GRAY ||
                      png.colorType == image::PNG_GRAY_ALPHA;
    decoded = image::getPngColorProfile(png.color, gray, profile, error);
  }
  if (!decoded)
    refuse(context, set, what, error);
  return decoded;
}

bool convertSetColors(Context &context, const resources::CatalogSet &set,
                      const std::string &what, uint8_t depth,
                      const image::ColorProfile &profile,
                      image::ColorTarget target, image::Bitmap &bitmap,
                      image::ColorOutput &output) {
  bool converted = false;
  std::string error;
  if (!image::convertColors(bitmap, profile, target, output, converted,
                            error)) {
    refuse(context, set, what, error);
    return false;
  }

  if (depth == 16)
    context.warn(set, what + " has 16 bits per sample and is stored with 8.",
                 "Unsupported Configuration");
  if (converted)
    context.warn(set,
                 what + " has the colors of an " + profile.source +
                     " and is converted to sRGB.",
                 "Unsupported Configuration");
  return true;
}

} // namespace compile
