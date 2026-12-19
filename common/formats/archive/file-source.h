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
// It counts the bytes it read, for the statistics of the tools.

#include <atomic>
#include <functional>
#include <string>

#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace archive {

class FileSource : public archive::Source {
public:
  FileSource() : bytesRead(0) {}

  bool open(const std::string &path, std::string &error);

  uint64_t size() const override { return reader.getSize(); }
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // The number of bytes that were read so far, for the statistics.
  uint64_t getBytesRead() const { return bytesRead.load(); }

private:
  platform::FileReader reader;
  mutable std::atomic<uint64_t> bytesRead;
};

// The bytes read from 'file' from the call on, for a PhaseNotice: what was
// read before does not count. The file must outlive the function.
std::function<uint64_t()> bytesReadFromNow(const FileSource &file);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_FILE_SOURCE_H
