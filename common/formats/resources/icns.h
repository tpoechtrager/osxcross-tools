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

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_ICNS_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_ICNS_H

// Apple's icon files (.icns): "icns", the size of the file, and one element
// for each image, each with a type of four characters and its own size. All
// sizes are big-endian and count the 8 bytes of the header.

#include <string>
#include <vector>

namespace resources {

struct IcnsElement {
  std::string type; // four characters
  std::string data; // the content of a PNG file
};

// The type for a PNG image of points x points at the scale 1 or 2; nullptr
// for a size that has none.
const char *getIcnsType(int points, int scale);

// The content of the elements ic04 and ic05: "ARGB" and the four planes
// alpha, red, green and blue of 'rgba' (4 bytes for each pixel, straight
// alpha), each compressed by runs: a byte n below 128 is followed by n + 1
// bytes as they are, a byte from 128 on by one byte that is repeated n - 125
// times.
std::string encodeIcnsArgb(const std::vector<unsigned char> &rgba);

std::string writeIcns(const std::vector<IcnsElement> &elements);

// The width and height of a PNG file; false for other data.
bool getPngSize(const std::string &data, unsigned &width, unsigned &height);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_ICNS_H
