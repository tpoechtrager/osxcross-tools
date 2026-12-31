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

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_CREATE_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_CREATE_H

// An image of source folders or of an empty volume: collects the sources,
// builds an HFS+ or APFS volume and the disk around it and writes it.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/diskimage/collector.h"
#include "common/formats/diskimage/image-output.h"
#include "common/formats/image/gpt-writer.h"

namespace diskimage {

enum FileSystem { HFS_PLUS, APFS, APFS_CASE_SENSITIVE };

struct CreateRequest {
  CreateRequest()
      : overwrite(false), fileSystem(HFS_PLUS),
        layout(image::LAYOUT_GPT), sectors(0), hasUid(false), hasGid(false),
        hasMode(false), uid(0), gid(0), mode(0) {}

  std::vector<SourceEntry> sources; // none for an empty volume
  CollectRules rules;
  std::string image; // the final name
  bool overwrite;
  std::string volumeName;
  FileSystem fileSystem;
  image::DiskLayout layout;
  uint64_t sectors; // of the disk; 0 for what the sources need
  // Of the root folder, instead of what the sources give it.
  bool hasUid;
  bool hasGid;
  bool hasMode;
  uint32_t uid;
  uint32_t gid;
  unsigned mode;
  OutputFormat format;
  Progress progress;
};

// Writes the image. With SOURCE_DATE_EPOCH it depends neither on the time of
// the run nor on random numbers. 'leftOut' gets the path of a file of a
// source folder that is not in the volume because the image replaces it.
bool create(const CreateRequest &request, std::string &error,
            std::string *leftOut = nullptr);

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_CREATE_H
