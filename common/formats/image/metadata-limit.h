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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_METADATA_LIMIT_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_METADATA_LIMIT_H

// The metadata of a volume (names, attributes and the records made of them)
// is in memory while the volume is made. Whoever collects it and the writer
// of the file system count it against the same limit.

#include <cstdint>
#include <string>

namespace image {

const uint64_t MaxVolumeMetadata = 1ull << 30;

inline bool checkMetadataLimit(uint64_t bytes, uint64_t limit,
                               std::string &error) {
  if (bytes <= limit)
    return true;

  error = "the names and attributes need more than " + std::to_string(limit) +
          " bytes of memory";
  return false;
}

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_METADATA_LIMIT_H
