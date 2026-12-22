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

#ifndef OSXCROSS_COMMON_BASE_UTIL_GLOB_H
#define OSXCROSS_COMMON_BASE_UTIL_GLOB_H

// Shell patterns for file names.

#include <string>

namespace util {

// True if the whole name matches the pattern, as fnmatch() with no flags
// does in the C locale. "*" and "?" also match '/' and a leading '.'; a
// backslash quotes the next character; "[...]" has ranges, "!" or "^" for
// the complement and the classes "[:alpha:]" and so on. As on macOS, and
// unlike glibc, a "[" without "]" matches nothing, and a backslash at the
// end stands for itself. Bytes are compared as unsigned values.
bool matchGlob(const std::string &pattern, const std::string &name);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_GLOB_H
