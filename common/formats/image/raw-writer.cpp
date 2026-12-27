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
#include <cstring>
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

bool checkRawDisk(const Disk &disk, const archive::Source &raw,
                  std::string &error) {
  if (raw.size() != disk.sectors * SectorSize) {
    error = "the raw disk has the wrong size";
    return false;
  }

  std::vector<uint8_t> expected(static_cast<size_t>(PieceSize));
  std::vector<uint8_t> found(expected.size());

  for (const DiskPart &part : disk.parts) {
    const uint64_t size = part.contents->size();

    for (uint64_t at = 0; at < size;) {
      const size_t count =
          static_cast<size_t>(std::min(PieceSize, size - at));

      if (!part.contents->read(at, expected.data(), count, error) ||
          !raw.read(part.sector * SectorSize + at, found.data(), count, error))
        return false;

      if (memcmp(expected.data(), found.data(), count) != 0) {
        error = "the raw disk differs from the source";
        return false;
      }

      at += count;
    }
  }

  return true;
}

} // namespace image
