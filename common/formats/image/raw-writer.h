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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_RAW_WRITER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_RAW_WRITER_H

// The sectors of a disk as they are, without a container (UDRW of Apple's
// hdiutil).

#include <cstdint>
#include <functional>
#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/disk-volume.h"

namespace image {

// Writes all sectors of 'disk' to 'output'. The parts must cover the disk
// without gaps. 'progress', if set, is called with the bytes that are done
// and all of them.
bool writeRawDisk(const Disk &disk,
                  const std::function<void(uint64_t, uint64_t)> &progress,
                  compress::Sink &output, std::string &error);

// Whether 'raw' holds what writeRawDisk() writes for 'disk'.
bool checkRawDisk(const Disk &disk, const archive::Source &raw,
                  std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_RAW_WRITER_H
