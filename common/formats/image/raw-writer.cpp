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

#include "common/formats/image/raw-writer.h"

#include <algorithm>
#include <vector>

#include "common/formats/image/udif.h"

namespace image {

namespace {

const uint64_t PieceSize = 1u << 20;

} // unnamed namespace

bool writeRawDisk(const Disk &disk,
                  const std::function<void(uint64_t, uint64_t)> &progress,
                  compress::Sink &output, std::string &error) {
  const uint64_t total = disk.sectors * SectorSize;
  std::vector<uint8_t> buffer(static_cast<size_t>(PieceSize));
  uint64_t done = 0;

  for (const DiskPart &part : disk.parts) {
    if (part.sector * SectorSize != done) {
      error = "the parts of the disk have a gap";
      return false;
    }

    const uint64_t size = part.contents->size();

    for (uint64_t at = 0; at < size;) {
      const size_t count =
          static_cast<size_t>(std::min(PieceSize, size - at));

      if (!part.contents->read(at, buffer.data(), count, error))
        return false;

      if (!output.write(buffer.data(), count)) {
        error = "cannot write the disk image";
        return false;
      }

      at += count;
      done += count;

      if (progress)
        progress(done, total);
    }
  }

  if (done != total) {
    error = "the parts of the disk have a gap";
    return false;
  }

  return true;
}

} // namespace image
