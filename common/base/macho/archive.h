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

#ifndef OSXCROSS_COMMON_BASE_MACHO_ARCHIVE_H
#define OSXCROSS_COMMON_BASE_MACHO_ARCHIVE_H

// Static libraries: the ar format of the Mac, with long names in the BSD form
// ("#1/<length>") or, as GNU ar writes them, in the "//" member.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace macho {

struct ArchiveMember {
  std::string name;
  size_t offset; // of the content in the archive
  size_t size;
};

// True if the data starts with the magic of an ar archive.
bool isArchive(const uint8_t *data, size_t size);

// The members of an archive without its symbol tables and name table.
// Fails for data that is not an archive or that ends in the middle of a
// member. The error message does not name the file.
bool parseArchive(const uint8_t *data, size_t size,
                  std::vector<ArchiveMember> &members, std::string &error);

} // namespace macho

#endif // OSXCROSS_COMMON_BASE_MACHO_ARCHIVE_H
