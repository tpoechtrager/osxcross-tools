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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_FILE_SOURCE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_FILE_SOURCE_H

// An archive::Source on a file, read at offsets with platform::FileReader.
// It counts the bytes it read, for the statistics of the tools. A window can
// limit it to a part of the file (the data fork of a MacBinary file).

#include <atomic>
#include <functional>
#include <string>

#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace archive {

class FileSource : public archive::Source {
public:
  FileSource()
      : windowStart(0), windowSize(0), windowed(false), bytesRead(0) {}

  // Opens a file, the whole of it. The file that was open is closed and its
  // window is dropped, also if this call fails.
  bool open(const std::string &path, std::string &error);

  // From now on the source is the bytes [offset, offset + length) of the
  // file: size() is 'length' and offset 0 is the byte at 'offset'. Fails if
  // the range is not inside the file. Call it before the source is read.
  bool setWindow(uint64_t offset, uint64_t length, std::string &error);

  uint64_t size() const override {
    return windowed ? windowSize : reader.getSize();
  }
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // The device and file number of the open file (platform::FileInfo), so
  // that a program can tell whether a path is the file that it reads. The
  // window does not change them.
  bool getIdentity(uint64_t &device, uint64_t &file) const {
    return reader.getIdentity(device, file);
  }

  // The number of bytes that were read so far, for the statistics.
  uint64_t getBytesRead() const { return bytesRead.load(); }

private:
  platform::FileReader reader;
  uint64_t windowStart;
  uint64_t windowSize;
  bool windowed;
  mutable std::atomic<uint64_t> bytesRead;
};

// The bytes read from 'file' from the call on, for a PhaseNotice: what was
// read before does not count. The file must outlive the function.
std::function<uint64_t()> bytesReadFromNow(const FileSource &file);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_FILE_SOURCE_H
