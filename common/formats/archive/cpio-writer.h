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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_WRITER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_WRITER_H

// Writes a cpio archive in the portable ASCII format ("odc") into a Sink:
// for each entry addEntry() and then writeData() with exactly entry.size
// bytes, at the end finish(). The archive ends with the trailer and zeros up
// to a multiple of 512 bytes; CpioPadding says how many. Of CpioEntry the
// fields dev, ino, mode, uid, gid, nlink, rdev, mtime, size and name are
// used. A field that does not fit the format fails.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/cpio.h"
#include "common/formats/compress/sink.h"

namespace archive {

enum CpioPadding {
  // 0 to 511 zeros behind the trailer, as Apple's pkgutil writes it.
  PAD_TO_BLOCK,
  // 1 to 512 zeros, as Apple's pkgbuild writes a new payload.
  PAD_PAST_TRAILER
};

class CpioWriter {
public:
  explicit CpioWriter(compress::Sink &output,
                      CpioPadding padding = PAD_TO_BLOCK)
      : output(output), padding(padding), written(0), dataLeft(0),
        nextInode(0) {}

  // Fails, with the reason in 'error', also if the data of the entry before
  // is not complete, the output cannot be written or the name is that of
  // the trailer, "TRAILER!!!".
  bool addEntry(const CpioEntry &entry, std::string &error);
  bool writeData(const uint8_t *data, size_t size, std::string &error);

  // The inode of the trailer is one more than the largest of the entries, or
  // 0777777 if that is the largest.
  bool finish(std::string &error);

private:
  bool writeHeader(const CpioEntry &entry, std::string &error);
  bool put(const uint8_t *data, size_t size, std::string &error);

  compress::Sink &output;
  CpioPadding padding;
  uint64_t written;
  uint64_t dataLeft;
  uint64_t nextInode;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_WRITER_H
