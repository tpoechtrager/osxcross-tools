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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_DISK_COPY_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_DISK_COPY_H

// The disk of an existing image as the writers take it (disk-volume.h), so
// that it can be written again in another form. The sectors are copied as
// they are: no partition map or file system is built.

#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/image/disk-volume.h"
#include "common/formats/image/udif.h"

namespace image {

// What a file is that holds a disk.
enum DiskFile {
  // It ends in the trailer of UDIF; UdifImage says whether it can be read.
  DISK_UDIF,
  DISK_ENCRYPTED,
  // One of the files of a segmented UDIF image.
  DISK_SEGMENT,
  // A sparse image (UDSP).
  DISK_SPARSE,
  // Anything else, which may be a raw disk.
  DISK_OTHER
};

// Fails only if the file cannot be read.
bool classifyDiskFile(const archive::Source &file, DiskFile &type,
                      std::string &error);

// The disk of an open UDIF image, which must outlive 'disk': one part per
// block table with its name and number, and the sectors that the image does
// not store as free ranges. Tables with the same number are numbered anew.
// The tables have to cover the disk from the start to the number of sectors in
// the trailer, and their blocks all of their sectors. 'file' is the one that
// 'image' was opened with.
bool getUdifDisk(const archive::Source &file, const UdifImage &image,
                 Disk &disk, std::string &error);

// The disk of a raw disk image, which must outlive 'disk'. A partitioned disk
// is cut into parts at the ends of its partitions, as the images of Apple's
// tools are; another is one part. The file has to be a whole number of sectors
// with an intact partition map (only zeros may follow the disk of an MBR or an
// Apple partition map, nothing the copy of a GPT), an HFS+ volume or an APFS
// container that fits into it. 'force' takes any file of whole sectors. Neither
// takes a file that shows what is left of a damaged UDIF image; one that was
// cut before its property list cannot be told from other data. For those,
// 'damagedImage' is set.
bool getRawDisk(const archive::Source &file, bool force, Disk &disk,
                std::string &error, bool *damagedImage = nullptr);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_DISK_COPY_H
