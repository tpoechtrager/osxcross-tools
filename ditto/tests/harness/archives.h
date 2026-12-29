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

#ifndef OSXCROSS_DITTO_TESTS_HARNESS_ARCHIVES_H
#define OSXCROSS_DITTO_TESTS_HARNESS_ARCHIVES_H

// Reads the archives that ditto wrote, with the readers of common/.

#include <string>
#include <vector>

#include "common/formats/archive/cpio.h"

namespace harness {

// The names of a ZIP archive in their order, separated by spaces. Fails the
// test if the archive or the data of an entry cannot be read.
std::string zipNames(const std::string &path);

// The data of an entry of a ZIP archive.
std::string zipData(const std::string &path, const std::string &name);

struct CpioFile {
  archive::CpioEntry entry;
  std::string data;
};

// The entries of the bytes of a CPIO archive, without the trailer.
std::vector<CpioFile> cpioEntries(const std::string &bytes);

// Their names, separated by spaces.
std::string cpioNames(const std::string &bytes);

} // namespace harness

#endif // OSXCROSS_DITTO_TESTS_HARNESS_ARCHIVES_H
