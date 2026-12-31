/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_OWN_FILES_THREAD_H
#define OSXCROSS_MACHO_RUN_SUPPORT_OWN_FILES_THREAD_H

// Calls of the host library that open descriptors, kept out of the descriptor
// table that the program uses.

#include <functional>

// Runs CALL in a thread that has a descriptor table of its own and waits for
// it. For functions of the host library that open descriptors: those would get
// the lowest free numbers, which other threads of the program can use for dup2
// at the same time. Where the host has no such threads, CALL runs in the
// calling thread.
void runWithOwnFiles(const std::function<void()> &call);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_OWN_FILES_THREAD_H
