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

#include "common/formats/resources/icns.h"

#include <cstddef>
#include <cstdint>

namespace resources {
namespace {

void appendBE32(std::string &out, size_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>((value >> shift) & 0xFF);
}

unsigned readBE32(const std::string &data, size_t offset) {
  unsigned value = 0;

  for (size_t i = offset; i < offset + 4; ++i)
    value = (value << 8) | static_cast<unsigned char>(data[i]);

  return value;
}

// The planes of ARGB, see encodeIcnsArgb().
void appendRuns(std::string &out, const std::vector<unsigned char> &plane) {
  const size_t size = plane.size();
  const auto isRun = [&](size_t i) {
    return i + 2 < size && plane[i] == plane[i + 1] && plane[i] == plane[i + 2];
  };

  for (size_t i = 0; i < size;) {
    if (isRun(i)) {
      size_t length = 3;
      while (length < 130 && i + length < size && plane[i + length] == plane[i])
        ++length;
      out += static_cast<char>(length + 125);
      out += static_cast<char>(plane[i]);
      i += length;
      continue;
    }

    size_t end = i + 1;
    while (end < size && end - i < 128 && !isRun(end))
      ++end;
    out += static_cast<char>(end - i - 1);
    out.append(plane.begin() + i, plane.begin() + end);
    i = end;
  }
}

} // unnamed namespace

const char *getIcnsType(int points, int scale) {
  // The types of Apple's iconutil. It stores the images of 16 and 32 points at
  // scale 1 as ARGB (ic04, ic05); icp4 and icp5 take PNG. ImageIO of macOS 27
  // reads them, "iconutil -c iconset" does not.
  static const struct {
    int points;
    int scale;
    const char *type;
  } Types[] = {{16, 1, "icp4"},  {16, 2, "ic11"},  {32, 1, "icp5"},
               {32, 2, "ic12"},  {128, 1, "ic07"}, {128, 2, "ic13"},
               {256, 1, "ic08"}, {256, 2, "ic14"}, {512, 1, "ic09"},
               {512, 2, "ic10"}};

  for (const auto &entry : Types) {
    if (entry.points == points && entry.scale == scale)
      return entry.type;
  }

  return nullptr;
}

std::string encodeIcnsArgb(const std::vector<unsigned char> &rgba) {
  std::string out = "ARGB";
  std::vector<unsigned char> plane(rgba.size() / 4);

  for (const size_t channel : {3, 0, 1, 2}) {
    for (size_t i = 0; i < plane.size(); ++i)
      plane[i] = rgba[i * 4 + channel];

    appendRuns(out, plane);
  }

  return out;
}

std::string writeIcns(const std::vector<IcnsElement> &elements) {
  size_t size = 8;

  for (const IcnsElement &element : elements)
    size += 8 + element.data.size();

  std::string out = "icns";
  appendBE32(out, size);

  for (const IcnsElement &element : elements) {
    out += element.type;
    appendBE32(out, 8 + element.data.size());
    out += element.data;
  }

  return out;
}

bool getPngSize(const std::string &data, unsigned &width, unsigned &height) {
  // The signature, then the chunk IHDR with the width and height.
  if (data.size() < 24 || data.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) != 0 ||
      data.compare(12, 4, "IHDR") != 0)
    return false;

  width = readBE32(data, 16);
  height = readBE32(data, 20);
  return true;
}

} // namespace resources
