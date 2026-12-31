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

// What sources put into a volume. The program says which of them become
// entries of the root and whose contents are the volume, and how it is named.
//
// Links are followed for the sources themselves and kept below them. Extended
// attributes are kept; com.apple.FinderInfo and com.apple.ResourceFork become
// the Finder information and the resource fork.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/diskimage/collected-file.h"
#include "common/formats/image/hfsplus-writer.h"

namespace diskimage {

struct SourceEntry {
  std::string path;
  bool contents;    // of a folder: they are put at the top of the volume
  std::string name; // else: of the entry of the root
};

// Where programs differ.
struct CollectRules {
  CollectRules()
      : hardLinks(true), rootAttributes(false), skipSpecialFiles(false),
        refuseImage(false) {}

  bool hardLinks;        // several names of a file stay names of one file
  bool rootAttributes;   // and time, of a folder that is the volume
  bool skipSpecialFiles; // FIFOs, sockets and devices in folders; else an error
  bool refuseImage;      // an error also where the image could be left out
  std::vector<std::string> excluded; // names left out of the top of the volume
};

struct CollectOptions {
  CollectOptions()
      : latestTime(INT64_MAX), hasImage(false), imageDevice(0), imageFile(0),
        metadataLimit(image::MaxVolumeMetadata),
        maxEmbeddedAttribute(image::MaxInlineAttributeSize) {}

  // None for an empty volume, which belongs to the user who makes it. The
  // root folder has the mode and owner of the first.
  std::vector<SourceEntry> sources;
  std::string volumeName;
  CollectRules rules;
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
  // Entry 0 is the root, named as the volume.
  std::vector<image::VolumeInputEntry> entries;
  // The empty files. They have no data that a writer would read.
  std::vector<std::shared_ptr<const CollectedFile> > emptyFiles;
  // The path of the file of CollectOptions that was left out, if it was found.
  std::string leftOut;
};

bool collect(const CollectOptions &options, Collection &collection,
             std::string &error);

// Whether the empty files can be opened and are as they were collected; to
// be asked once the image is written.
bool checkEmptyFiles(const Collection &collection, std::string &error);

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTOR_H
