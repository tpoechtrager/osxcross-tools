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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFS_FORMAT_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFS_FORMAT_H

// Values of HFS+ that the reader (hfsplus.h) and the writer
// (hfsplus-writer.h) share (TN1150).

#include <cstddef>
#include <cstdint>

namespace image {

// Catalog node IDs.
const uint32_t HfsRootParentId = 1;
const uint32_t HfsRootFolderId = 2;
const uint32_t HfsExtentsFileId = 3;
const uint32_t HfsCatalogFileId = 4;
const uint32_t HfsAllocationFileId = 6;
const uint32_t HfsStartupFileId = 7;
const uint32_t HfsAttributesFileId = 8;
const uint32_t HfsFirstUserId = 16;

// Seconds between 1904-01-01 and 1970-01-01.
const int64_t HfsEpochOffset = 2082844800;

// Types of catalog records.
const uint16_t HfsFolderRecord = 1;
const uint16_t HfsFileRecord = 2;
const uint16_t HfsFolderThreadRecord = 3;
const uint16_t HfsFileThreadRecord = 4;

// The private folders of hard links, directly below the root: of the inodes
// of files, which starts with four NULs, and of directories.
const char16_t HfsInodeFolderName[] = u"\0\0\0\0HFS+ Private Data";
const char16_t HfsDirectoryInodeFolderName[] =
    u".HFS+ Private Directory Data\r";

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFS_FORMAT_H
