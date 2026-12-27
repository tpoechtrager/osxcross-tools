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

#ifndef OSXCROSS_COMMON_BASE_UTIL_STANDARD_OUTPUT_H
#define OSXCROSS_COMMON_BASE_UTIL_STANDARD_OUTPUT_H

namespace util {

// For the end of main(): writes what is left in the buffers of std::cout and
// stdout. Returns 'status', the exit status so far. If any output was lost,
// for example because the file system is full, it prints an error in the name
// of 'tool' and returns 1 in place of 0.
int finishStandardOutput(const char *tool, int status);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_STANDARD_OUTPUT_H
