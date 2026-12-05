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

#ifndef OSXCROSS_CODESIGN_PROGRAM_CODESIGN_H
#define OSXCROSS_CODESIGN_PROGRAM_CODESIGN_H

namespace program {

// The codesign program: signs, verifies and displays code, or removes
// signatures. Returns the exit status: 0 on success, 1 if an operation
// failed, 2 for a usage error.
int codesign(int argc, char **argv);

} // namespace program

#endif // OSXCROSS_CODESIGN_PROGRAM_CODESIGN_H
