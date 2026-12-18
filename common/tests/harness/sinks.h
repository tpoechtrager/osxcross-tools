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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_SINKS_H
#define OSXCROSS_COMMON_TESTS_HARNESS_SINKS_H

// Sinks for the tests that write files (POSIX only, like the test runner).

#include <cstdio>
#include <string>

#include "common/formats/compress/sink.h"

namespace harness {

// Writes to a file. With 'sparse', blocks of zeros are skipped with a seek,
// so that a file of many GiB takes no disk space and no time.
class FileSink : public compress::Sink {
public:
  FileSink(const std::string &path, bool sparse);
  ~FileSink();

  bool write(const uint8_t *data, size_t size) override;

  // Closes the file and makes it as long as everything that was written.
  bool close();

  bool opened() const { return file != nullptr; }

private:
  std::FILE *file;
  bool sparse;
  uint64_t position;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_SINKS_H
