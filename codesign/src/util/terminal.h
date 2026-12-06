/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_UTIL_TERMINAL_H
#define OSXCROSS_CODESIGN_UTIL_TERMINAL_H

// Asking for a password at the terminal.

#include <string>

namespace util {

// True if the standard input and the standard error are terminals, so
// that a prompt reaches a user who can answer it.
bool isInteractive();

// Writes 'prompt' to the standard error and reads a line from the standard
// input with the echo of the terminal turned off. False if the session is
// not interactive or the input ends before a line.
bool readPassword(const std::string &prompt, std::string &password);

} // namespace util

#endif // OSXCROSS_CODESIGN_UTIL_TERMINAL_H
