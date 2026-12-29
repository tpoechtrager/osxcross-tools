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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_COPY_FILE_SOURCE_H
#define OSXCROSS_DITTO_COPY_FILE_SOURCE_H

// The data of a source file, which another process may write while it is
// read.

#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace copy {

class FileSource : public archive::Source {
public:
  // How often size() follows a file that grew.
  static const unsigned MaxRounds = 8;

  // Without 'follow', size() is that of the opening, and a read fails if the
  // file has another size afterwards: an archive has the size before the
  // data. With 'follow', for a copy, a read that reaches size() looks for
  // more, so that what the file had by then is read too. This is done at most
  // MaxRounds times, so that a file that keeps growing ends.
  // In both, a file that shrank is an error.
  FileSource(const platform::FileReader &reader, bool follow)
      : reader(reader), follow(follow), end(reader.getSize()), rounds(0) {}

  uint64_t size() const override { return end; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  const platform::FileReader &reader;
  const bool follow;
  mutable uint64_t end;
  mutable unsigned rounds;
};

} // namespace copy

#endif // OSXCROSS_DITTO_COPY_FILE_SOURCE_H
