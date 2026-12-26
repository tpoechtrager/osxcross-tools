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

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_DEVELOPER_LOG_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_DEVELOPER_LOG_H

#include "program/session.h"

namespace program {

// The command "log": prints Apple's log of a submission, or writes it to the
// file of the second operand.
int runLog(const Session &session);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_DEVELOPER_LOG_H
