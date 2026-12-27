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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_JPEG_INFO_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_JPEG_INFO_H

// Reads the markers of a JPEG file without decoding it, for callers that store
// the file unchanged. Baseline, extended and progressive Huffman files with 8
// bits are accepted. Checked are the segment lengths, the tables that the frame
// and the scans name, the components and parameters of the scans, that each
// scan has data and that the file ends with EOI. The refinements of
// progressive files are not followed. The entropy coded data is only searched
// for markers, so damage inside of it is not found.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"

namespace image {

struct JpegInfo {
  uint32_t width = 0;
  uint32_t height = 0;
  uint8_t components = 0; // 1, 3 or 4
  bool progressive = false;
  uint16_t orientation = 1; // of Exif
  util::Bytes icc;          // the joined APP2 profile; empty without one
  int adobeTransform = -1;  // of APP14 "Adobe": 0 none, 1 YCbCr, 2 YCCK
  size_t trailing = 0;      // bytes after EOI
};

bool readJpegInfo(const uint8_t *data, size_t size, JpegInfo &info,
                  std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_JPEG_INFO_H
