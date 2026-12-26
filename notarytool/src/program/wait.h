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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_WAIT_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_WAIT_H

#include <string>

#include "program/session.h"

namespace program {

// Waits for the submission and prints the result, for "wait" and for "submit"
// with --wait. The exit status is 0 only if Apple accepted it.
int waitAndPrint(const Session &session, const std::string &id);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_WAIT_H
