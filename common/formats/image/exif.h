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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_EXIF_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_EXIF_H

// The part of Exif that the image readers need.

#include <cstddef>
#include <cstdint>

namespace image {

// The orientation (tag 274) of the first directory of the TIFF structure
// data[0, size), 1 if it has none. Returns false if the header or that
// directory is damaged, or the tag is not one short from 1 to 8 or is there
// twice.
bool readExifOrientation(const uint8_t *data, size_t size,
                         uint16_t &orientation);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_EXIF_H
