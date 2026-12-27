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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_HDIUTIL_CREATE_CREATE_H
#define OSXCROSS_HDIUTIL_CREATE_CREATE_H

// hdiutil create: collects the sources, if there are any, builds an HFS+ or
// APFS volume and the disk around it and writes the image.

#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

#include "common/formats/image/gpt-writer.h"
#include "common/formats/image/udif.h"

namespace create {

enum FileSystem { HFS_PLUS, APFS, APFS_CASE_SENSITIVE };

struct Options {
  Options()
      : hasVolumeName(false), compression(image::UDIF_ZLIB), level(1),
        fileSystem(HFS_PLUS), layout(image::LAYOUT_GPT), sectors(0),
        overwrite(false), hasUid(false), hasGid(false), hasMode(false), uid(0),
        gid(0), mode(0), raw(false), quiet(false), plist(false),
        puppetStrings(false) {}

  std::vector<std::string> sources; // none for an empty volume
  std::string image; // with ".dmg"
  bool hasVolumeName;
  std::string volumeName;
  uint32_t compression; // see image::UdifWriterOptions
  int level;
  FileSystem fileSystem;
  image::DiskLayout layout;
  uint64_t sectors; // of the disk (-size); 0 for what the sources need
  bool overwrite;
  // Of the root folder (-uid, -gid, -mode).
  bool hasUid;
  bool hasGid;
  bool hasMode;
  uint32_t uid;
  uint32_t gid;
  unsigned mode;
  bool raw; // UDRW: the disk without a container
  bool quiet;
  bool plist;
  bool puppetStrings;
};

// Writes the image. 'out' gets the progress and the name of the image.
bool run(const Options &options, std::ostream &out, std::string &error);

} // namespace create

#endif // OSXCROSS_HDIUTIL_CREATE_CREATE_H
