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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_APFS_DATA_HASHES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_APFS_DATA_HASHES_H

// Reading data of a sealed volume with a check of its hashes.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "common/formats/image/volume.h"

namespace image {
namespace apfs {

// Reads 'size' bytes at 'offset'.
typedef std::function<bool(uint64_t offset, uint8_t *buffer, size_t size,
                           std::string &error)>
    DataRead;

// Reads 'size' bytes at 'offset' of data that has 'dataSize' bytes, and
// checks the hashes of all ranges that these bytes are in. The range must be
// inside the data.
//
// 'read' is called for whole ranges of the hashes up to the end of the data,
// and with 'stored' also for the bytes behind it that belong to its last
// block: the hash of stored data covers them. The hash of uncompressed
// content has zeros there.
//
// Fails for data without a hash. If it fails, the buffer can have data that
// was not checked. Several threads can call this.
bool readHashed(const DataHashes &hashes, uint64_t dataSize, bool stored,
                const DataRead &read, uint64_t offset, uint8_t *buffer,
                size_t size, std::string &error);

} // namespace apfs
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_APFS_DATA_HASHES_H
