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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_IMAGE_H
#define OSXCROSS_COMMON_TESTS_HARNESS_IMAGE_H

#include <map>
#include <string>

#include "common/formats/archive/file-source.h"
#include "common/formats/image/apfs/volume.h"

namespace harness {

// The listing of an image by common/tests/scripts/udif-check.py and then of
// its volume by hfs-check.py or apfs-check.py, which leaves the volume in
// ut::tmpDir() + "/volume.raw". Ends the test with a failure if one of them
// finds damage.
std::string listImage(const std::string &path);

// The whole disk of a UDIF image, or the file itself if it is none.
std::string readDisk(const std::string &path);

// An APFS container file as the readers of common/ see it.
struct Volume {
  explicit Volume(const std::string &path);
  std::string read(const std::string &name);

  archive::FileSource source;
  image::apfs::Container container;
  image::apfs::ApfsVolume volume;
  image::apfs::VolumeInfo info;
  std::map<std::string, image::VolumeEntry> entries;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_IMAGE_H
