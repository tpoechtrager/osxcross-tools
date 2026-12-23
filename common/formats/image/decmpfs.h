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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_DECMPFS_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_DECMPFS_H

// HFS compression (decmpfs), as HFS+ and APFS have it: the attribute
// com.apple.decmpfs names the type and the uncompressed size of a file, and
// the data is in the attribute or in the resource fork. The types are zlib (3
// and 4), LZVN (7 and 8), stored (9 and 10), LZFSE (11 and 12) and LZBITMAP (13
// and 14), with the data in the attribute (odd types) or in the resource fork
// (even types).
// LZFSE needs the LZFSE library (see compress/lzfse.h); without it a read of
// such a file fails. Other types make a read fail.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/formats/image/volume.h"

namespace image {

// The largest attribute that a reader loads.
const size_t MaxDecmpfsAttribute = 1u << 20;

// Reads 'size' bytes from 'offset' of the resource fork of a file. It must
// fail for a range that is not inside the fork: the offsets come from the
// block table in the fork, which can be damaged.
typedef std::function<bool(uint64_t offset, uint8_t *buffer, size_t size,
                           std::string &error)>
    ForkRead;

// Takes the attribute of a compressed file and sets storage, compression,
// size and inlineData of the entry. For COMPRESSED_RSRC the caller then sets
// rsrcSize and finds the data of the fork. An attribute that is missing
// (empty) or not one of decmpfs gives UNSUPPORTED with compression 0 and
// leaves the size. Fails for a size that is implausible.
bool parseDecmpfs(const std::vector<uint8_t> &attribute, VolumeEntry &entry,
                  std::string &error);

// Reads 'size' bytes of the content from 'offset' of an entry that
// parseDecmpfs() filled; the range must be inside entry.size. 'readFork' is
// called for COMPRESSED_RSRC only. Several threads can call this.
bool readDecmpfs(const VolumeEntry &entry, const ForkRead &readFork,
                 uint64_t offset, uint8_t *buffer, size_t size,
                 std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_DECMPFS_H
