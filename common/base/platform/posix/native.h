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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_POSIX_NATIVE_H
#define OSXCROSS_COMMON_BASE_PLATFORM_POSIX_NATIVE_H

// What the files of platform/posix/ share.

#include <cstdint>

#include <sys/stat.h>

namespace platform {
namespace posix {

// The modification time of 'st' in nanoseconds since 1970-01-01, clamped to
// the range of int64_t (the years 1677 to 2262). File systems such as ext4
// and tmpfs hold later times, which an archive can set.
int64_t getModificationTime(const struct stat &st);

// FileInfo of what stat() says.
void describeFile(const struct stat &st, FileInfo &info);

} // namespace posix
} // namespace platform

#endif
