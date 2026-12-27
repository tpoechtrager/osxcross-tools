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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_WRITER_H

// A writer for UDIF disk images (.dmg), in the layout that the reader of
// udif.h takes: the compressed blocks, the property list with one block table
// per part of the disk and the trailer. A block is at most 2048 sectors of
// one part. Parts that are not used become "ignore" blocks, zeros "zero"
// blocks, and a block that does not get smaller is stored raw. The blocks
// are compressed by several threads; the output does not depend on their
// number.

#include <cstdint>
#include <functional>
#include <string>

#include "common/formats/compress/sink.h"
#include "common/formats/image/disk-volume.h"
#include "common/formats/image/udif.h"

namespace image {

struct UdifWriterOptions {
  UdifWriterOptions() : compression(UDIF_ZLIB), level(1), threads(1) {}

  // UDIF_ZLIB, UDIF_BZIP2, UDIF_LZMA, UDIF_LZFSE or UDIF_RAW (see udif.h).
  uint32_t compression;
  // Of zlib and xz, 0 to 9. 0 stores the blocks raw. bzip2 (always with
  // blocks of 900000 bytes) and LZFSE take no level.
  int level;
  unsigned threads;
  // Called with the bytes of the disk that are done, and all of them.
  std::function<void(uint64_t, uint64_t)> progress;
};

// Writes the image of 'disk' to 'output'. Fails with a reason if a source
// cannot be read, the output fails or the disk has too many blocks for a
// property list that can be read again.
bool writeUdif(const Disk &disk, const UdifWriterOptions &options,
               compress::Sink &output, std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_UDIF_WRITER_H
