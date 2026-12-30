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

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTOR_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTOR_H

// What source folders and files put into a volume, by the rules of hdiutil
// of macOS 27:
//
//   - one folder (or a link to one): its contents
//   - one folder with the extension .app, .bundle, .kext or .pkg: the folder
//   - one file: the file (for a link, under the name of its target)
//   - several sources: each of them under its name
//
// Links are followed for the sources themselves and kept below them. Names of
// a file that is hard linked stay names of one file. Extended attributes are
// kept; com.apple.FinderInfo and com.apple.ResourceFork become the Finder
// information and the resource fork. Those of the folder whose contents are
// the volume are not.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/diskimage/collected-file.h"
#include "common/formats/image/hfsplus-writer.h"

namespace diskimage {

struct CollectOptions {
  CollectOptions()
      : latestTime(INT64_MAX), hasImage(false), imageDevice(0), imageFile(0),
        metadataLimit(image::MaxVolumeMetadata),
        maxEmbeddedAttribute(image::MaxInlineAttributeSize) {}

  std::vector<std::string> sources; // at least one
  // Later modification times are lowered to it.
  int64_t latestTime;
  // The file that the image replaces, if there is one. It is left out of a
  // source folder; an error if it is a source under another name.
  bool hasImage;
  uint64_t imageDevice;
  uint64_t imageFile;
  // The most bytes of names, link targets and attributes that are kept.
  uint64_t metadataLimit;
  // The largest attribute value that the file system keeps with its metadata.
  // Larger ones are not kept here, they are read again when they are written.
  size_t maxEmbeddedAttribute;
};

struct Collection {
  // Entry 0 is the root; its name, the name of the volume, is that of the
  // sources.
  std::vector<image::VolumeInputEntry> entries;
  // The empty files. They have no data that a writer would read.
  std::vector<std::shared_ptr<const CollectedFile> > emptyFiles;
};

bool collect(const CollectOptions &options, Collection &collection,
             std::string &error);

// Whether the empty files can be opened and are as they were collected; to
// be asked once the image is written.
bool checkEmptyFiles(const Collection &collection, std::string &error);

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTOR_H
