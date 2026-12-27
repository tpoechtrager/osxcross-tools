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

#ifndef OSXCROSS_ACTOOL_COMPILE_SLICING_H
#define OSXCROSS_ACTOOL_COMPILE_SLICING_H

// The "resizing" of an image: actool keeps the caps and a center of the size
// that the set gives, and cuts away the rest.

#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/image/car.h"
#include "common/formats/resources/asset-catalog.h"

namespace compile {

// What is kept of an axis of an image, in pixels: the first 'start', 'center'
// after them and the last 'end'.
struct Cut {
  uint32_t start, center, end, size; // 'size' of the image
  uint32_t length() const { return start + center + end; }
};

struct Slicing {
  image::CarLayout layout = image::CAR_UNSLICED;
  Cut horizontal, vertical;
  // The center did not fit and was made smaller.
  bool clipped = false;

  // The parts for the image that is cut.
  image::CarSlicing getParts() const;
};

// Returns false for values that are not sizes in pixels.
bool readSlicing(const resources::CatalogResizing &resizing, uint32_t width,
                 uint32_t height, Slicing &slicing, std::string &error);

// The pixels of 'bytes' per pixel that are kept.
util::Bytes cutPixels(const util::Bytes &pixels, size_t bytes,
                      const Slicing &slicing);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_SLICING_H
