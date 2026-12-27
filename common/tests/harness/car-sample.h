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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_CAR_SAMPLE_H
#define OSXCROSS_COMMON_TESTS_HARNESS_CAR_SAMPLE_H

// A small asset catalog with every kind of rendition that CarWriter knows, for
// the tests and the fuzz target of the reader. Header only, so that the fuzz
// target needs no other file.

#include <cstdint>
#include <stdexcept>
#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car.h"

namespace harness {

// Rows with values that change, and half of the pixels transparent.
inline image::CarBitmap makeCarBitmap(uint32_t size,
                                      image::CarPixelFormat format,
                                      image::CarCompression compression) {
  image::CarBitmap bitmap;
  bitmap.fileName = "image" + std::to_string(size) + ".png";
  bitmap.width = bitmap.height = size;
  bitmap.format = format;
  bitmap.intent = image::CAR_ORIGINAL;
  bitmap.compression = compression;
  const size_t row = size * image::getCarPixelSize(format);
  for (size_t i = 0; i < row * size; ++i)
    bitmap.pixels.push_back(i % row < row / 2 ? 0
                                              : static_cast<uint8_t>(i / row));
  return bitmap;
}

inline util::Bytes makeCarSample(image::CarProfile profile) {
  using namespace image;
  CarWriter writer({profile, "12.0", "sample 1", ""});
  std::string error;
  const auto require = [&](bool success) {
    if (!success)
      throw std::runtime_error(error);
  };

  const bool mac = profile == CAR_MACOS;
  require(writer.addBitmap("Image", {{CAR_SCALE, 1}},
                           makeCarBitmap(8, CAR_BGRA8, CAR_GZIP), error));
  require(writer.addBitmap("Image", {{CAR_SCALE, 2}, {CAR_GAMUT, 1}},
                           makeCarBitmap(4, CAR_RGBA_HALF, CAR_UNCOMPRESSED),
                           error));
  require(writer.addBitmap("Gray", {{CAR_SCALE, 1}, {CAR_DIRECTION, 4}},
                           makeCarBitmap(16, CAR_GRAY_ALPHA8, CAR_GZIP),
                           error));
  require(writer.addColor("Folder/Gr\xc3\xbcn", {},
                          {CAR_DISPLAY_P3, {0, 1, 0, 1}, "systemGreenColor"},
                          error));
  require(writer.addColor("Folder/Gr\xc3\xbcn", {{CAR_APPEARANCE, 1}},
                          {CAR_GRAY, {0.5, 1}, ""}, error));
  require(writer.addData(
      "Data", {}, {util::toBytes("{\"key\": 1}"), "public.json"}, error));
  CarKey key;
  if (!mac)
    key[CAR_IDIOM] = 1;
  require(
      writer.addIconSizes("AppIcon", key, {{16, 16, 1}, {32, 32, 2}}, error));
  key[CAR_SCALE] = 1;
  for (uint16_t index : {1, 2}) {
    key[CAR_DIMENSION2] = index;
    require(writer.addIcon(
        "AppIcon", key, makeCarBitmap(16 * index, CAR_BGRA8, CAR_GZIP), error));
  }
  compress::MemorySink sink;
  require(writer.write(sink, error));
  return sink.bytes;
}

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_CAR_SAMPLE_H
