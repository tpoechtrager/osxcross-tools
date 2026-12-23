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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_VOLUME_LISTER_H
#define OSXCROSS_COMMON_TESTS_HARNESS_VOLUME_LISTER_H

// The listing of a volume in the format of the expected files that
// scripts/fixtures/hfsplus.py and apfs.py write.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/image/volume.h"

namespace harness {

// Reads the content in pieces of 'piece' bytes and returns the SHA-1, or
// "ERROR" if a read fails, whose message goes into 'error'.
std::string hashContent(const image::Volume &volume,
                        const image::VolumeEntry &entry, size_t piece,
                        std::string &error);

// The text of an expected file. The files of the LZFSE kinds (zip/lzfse-*)
// cannot be read without the LZFSE library, so their line ends with ERROR.
std::string expectedListing(const std::vector<uint8_t> &expected);

class VolumeLister : public image::VolumeVisitor {
public:
  explicit VolumeLister(const image::Volume &volume, size_t piece = 1 << 20)
      : volume(volume), piece(piece) {}

  Action entry(const image::VolumeEntry &e) override;

  const image::Volume &volume;
  size_t piece;
  std::string text;
  // The messages of the files and links that cannot be read: "path: message"
  // lines.
  std::string errors;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_VOLUME_LISTER_H
