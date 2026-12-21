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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_KNOWN_ARCHIVES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_KNOWN_ARCHIVES_H

// For the tests of the programs: the real table of known archives cannot hold
// a test file, so a table with the file replaces it for a scope.

#include <string>

#include "common/formats/archive/known-archives.h"

namespace harness {

class KnownArchiveFixture {
public:
  // Puts the file at 'path' into the table of known archives as Xcode 3.1,
  // 9M2199 (with its SHA-256, confirmed by xcodereleases). With 'right' false
  // the SHA-256 is that of another file of the same size. With 'dataFork'
  // the entry is the data fork of a MacBinary file (the length is read from
  // the header at offset 83), as for the disk images of old Xcode downloads.
  explicit KnownArchiveFixture(const std::string &path, bool right = true,
                               bool dataFork = false);

  // Brings the built-in table back.
  ~KnownArchiveFixture();

  KnownArchiveFixture(const KnownArchiveFixture &) = delete;
  KnownArchiveFixture &operator=(const KnownArchiveFixture &) = delete;

private:
  std::string sha256;
  archive::KnownArchive table[1];
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_KNOWN_ARCHIVES_H
