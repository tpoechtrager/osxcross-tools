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

#include "compile/slicing.h"

#include <algorithm>

#include "common/base/util/text.h"

namespace compile {
namespace {

// A number of pixels; 0 without the value.
bool readSize(const resources::CatalogNumber &number, uint32_t &size) {
  size = 0;
  if (number.text.empty())
    return true;

  // "4" or "4.0"
  size_t i = 0;
  uint32_t value = 0;
  for (; i < number.text.size() && number.text[i] >= '0' &&
         number.text[i] <= '9';
       ++i) {
    value = value * 10 + static_cast<uint32_t>(number.text[i] - '0');
    if (value > image::MaxCarDimension)
      return false;
  }
  if (!i || (i < number.text.size() &&
             (number.text[i] != '.' ||
              number.text.find_first_not_of('0', i + 1) != std::string::npos)))
    return false;

  size = value;
  return true;
}

// The first cap is kept, then the center and the last cap get what is left.
Cut makeCut(uint32_t size, uint32_t start, uint32_t center, uint32_t end,
            bool &clipped, bool explicitCenter) {
  Cut cut;
  cut.size = size;
  cut.start = std::min(start, size);
  cut.center = std::min(center, size - cut.start);
  cut.end = std::min(end, size - cut.start - cut.center);
  clipped = clipped || (explicitCenter && cut.center < center);
  return cut;
}

Cut keepAll(uint32_t size) { return {0, size, 0, size}; }

} // unnamed namespace

bool readSlicing(const resources::CatalogResizing &resizing, uint32_t width,
                 uint32_t height, Slicing &slicing, std::string &error) {
  const bool nine = resizing.mode == "9-part";
  const bool horizontal = nine || resizing.mode == "3-part-horizontal";
  const bool vertical = nine || resizing.mode == "3-part-vertical";
  if (!horizontal && !vertical) {
    error = "the resizing mode \"" + util::escape(resizing.mode) + "\"";
    return false;
  }

  uint32_t centerWidth, centerHeight, top, left, bottom, right;
  if (!readSize(resizing.centerWidth, centerWidth) ||
      !readSize(resizing.centerHeight, centerHeight) ||
      !readSize(resizing.top, top) || !readSize(resizing.left, left) ||
      !readSize(resizing.bottom, bottom) || !readSize(resizing.right, right)) {
    error = "a size of the resizing that is not a number of pixels";
    return false;
  }

  slicing.clipped = false;
  slicing.horizontal =
      horizontal
          ? makeCut(width, left, centerWidth ? centerWidth : 1, right,
                    slicing.clipped, centerWidth != 0)
          : keepAll(width);
  slicing.vertical =
      vertical ? makeCut(height, top, centerHeight ? centerHeight : 1, bottom,
                         slicing.clipped, centerHeight != 0)
               : keepAll(height);

  // Without a mode the center is stretched.
  const bool tile = resizing.centerMode == "tile";
  if (nine)
    slicing.layout = tile ? image::CAR_NINE_TILE : image::CAR_NINE_STRETCH;
  else if (horizontal)
    slicing.layout =
        tile ? image::CAR_HORIZONTAL_TILE : image::CAR_HORIZONTAL_STRETCH;
  else
    slicing.layout =
        tile ? image::CAR_VERTICAL_TILE : image::CAR_VERTICAL_STRETCH;
  return true;
}

image::CarSlicing Slicing::getParts() const {
  image::CarSlicing result = {layout, {}, horizontal.length(),
                              vertical.length()};
  if (layout == image::CAR_UNSLICED)
    return result;

  // The x and the width of the columns, and the y from the bottom and the
  // height of the rows from the top.
  typedef std::pair<uint32_t, uint32_t> Span;
  const Span columns[] = {{0, horizontal.start},
                          {horizontal.start, horizontal.center},
                          {horizontal.start + horizontal.center,
                           horizontal.end}};
  const Span rows[] = {{vertical.center + vertical.end, vertical.start},
                       {vertical.end, vertical.center},
                       {0, vertical.end}};

  const bool nine = layout == image::CAR_NINE_TILE ||
                    layout == image::CAR_NINE_STRETCH;
  const bool across = layout == image::CAR_HORIZONTAL_TILE ||
                      layout == image::CAR_HORIZONTAL_STRETCH;

  if (nine) {
    for (const Span &row : rows)
      for (const Span &column : columns)
        result.parts.push_back(
            {column.first, row.first, column.second, row.second});
  } else if (across) {
    for (const Span &column : columns)
      result.parts.push_back(
          {column.first, 0, column.second, vertical.length()});
  } else {
    for (const Span &row : rows)
      result.parts.push_back(
          {0, row.first, horizontal.length(), row.second});
  }
  return result;
}

util::Bytes cutPixels(const util::Bytes &pixels, size_t bytes,
                      const Slicing &slicing) {
  const Cut &across = slicing.horizontal, &down = slicing.vertical;
  util::Bytes result;
  result.reserve(size_t(across.length()) * down.length() * bytes);

  const auto appendRow = [&](uint32_t y) {
    const uint8_t *row = pixels.data() + size_t(y) * across.size * bytes;
    result.insert(result.end(), row,
                  row + size_t(across.start + across.center) * bytes);
    result.insert(result.end(), row + size_t(across.size - across.end) * bytes,
                  row + size_t(across.size) * bytes);
  };

  for (uint32_t y = 0; y < down.start + down.center; ++y)
    appendRow(y);
  for (uint32_t y = down.size - down.end; y < down.size; ++y)
    appendRow(y);
  return result;
}

} // namespace compile
