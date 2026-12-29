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


#ifndef OSXCROSS_COMMON_BASE_PLATFORM_ATTRIBUTES_H
#define OSXCROSS_COMMON_BASE_PLATFORM_ATTRIBUTES_H

// The extended attributes of one entry of the file system, a symbolic link
// included: links are never followed. The names are those of macOS; on Linux
// an attribute is stored with "user." in front and only those are listed, on
// FreeBSD the namespace of the user holds them. The functions set errno on
// failure; it is ENOTSUP where the system or the file system has no
// attributes (always on OpenBSD and Windows).

#include <cstdint>
#include <string>
#include <vector>

namespace platform {

// The names, sorted by their bytes.
bool listAttributes(const std::string &path, std::vector<std::string> &names);

// A value of more than 'limit' bytes is not read: false with errno EFBIG.
bool readEntryAttribute(const std::string &path, const std::string &name,
                        std::vector<uint8_t> &data,
                        uint64_t limit = UINT64_MAX);

// Creates or replaces the attribute. A file or directory without write
// permission of its owner gets it while the attribute is set. Linux has no
// attributes of symbolic links in the namespace of the user (errno EPERM).
bool writeEntryAttribute(const std::string &path, const std::string &name,
                         const std::vector<uint8_t> &data);

// The same for a file or directory that is open, through its descriptor
// (FileReader::handle, FileWriter::handle, Directory::handle), so that no
// name is looked up again. Symbolic links have no descriptor.
bool listHandleAttributes(intptr_t handle, std::vector<std::string> &names);
bool readHandleAttribute(intptr_t handle, const std::string &name,
                         std::vector<uint8_t> &data,
                         uint64_t limit = UINT64_MAX);
bool writeHandleAttribute(intptr_t handle, const std::string &name,
                          const std::vector<uint8_t> &data);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_ATTRIBUTES_H
