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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_EXEC_ERRORS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_EXEC_ERRORS_H

// Whether execve of a file would fail, asked before anything changes for it.

#include <string>
#include <vector>

// The errno that execve of 'path' fails with on Darwin or will most likely fail
// with here, or 0.
int execError(const std::string &path, const std::string &dir = {});

#ifdef __linux__
// Whether Linux would fail execve of 'path' with 'av' and 'ev' with E2BIG.
// 'file' names the same file for reading it now: 'path' may be relative to a
// directory that the process has not entered yet.
bool execTooBig(const std::string &path, const std::string &file,
                const std::vector<char *> &av, const std::vector<char *> &ev);
#endif

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_EXEC_ERRORS_H
