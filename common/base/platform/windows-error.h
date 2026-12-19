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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_ERROR_H
#define OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_ERROR_H

// The errno value for an error of Windows, and the text of an errno value.
// Like windows-path.h, this has no system calls and is built everywhere for
// the tests.

#include <string>

namespace platform {
namespace windows {

// The errno for a result of GetLastError() or WSAGetLastError(); EIO for
// an unknown one.
int getErrno(unsigned long error);

// The words that glibc's strerror() has for the errno values that the
// tools meet, so that the messages are the same on every system. Empty for
// other values.
std::string getErrorText(int error);

} // namespace windows
} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_ERROR_H
