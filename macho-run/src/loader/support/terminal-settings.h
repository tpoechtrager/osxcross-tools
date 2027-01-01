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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_TERMINAL_SETTINGS_H
#define OSXCROSS_MACHO_RUN_SUPPORT_TERMINAL_SETTINGS_H

#include <sys/types.h>

// The terminals that macho-run was started on: its standard descriptors and its
// controlling terminal. A program may change their settings like those of any
// other terminal. The outermost macho-run (not one that another macho-run
// started, nor a forked child) puts them back to what they were before the
// first change when it ends or stops. A nested run or a forked child tells the
// outermost one what the settings were before its first change, and leaves them
// as its program left them, as a process does on macOS.
//
// Only on a Linux host: elsewhere programs cannot change terminal settings and
// these functions do nothing.
namespace terminal {

// Once, before the program runs. 'guestChild': another macho-run started this
// one. 'inheritedFd': the descriptor that prepareExec() of the image before an
// execve returned, or -1. 'native': the program runs in a helper process.
void start(bool guestChild, int inheritedFd, bool native);

// The helper of --native, which the loader stops and continues with itself; it
// ignores the stop signals. 0 or less: none.
void setHelper(pid_t pid);

// In the child of a fork.
void forked();

// Before the program changes the settings of the terminal 'fd'.
void willChange(int fd);

// Puts the saved settings back; does nothing unless this is the outermost run.
// restore, suspend and resume are async-signal-safe with glibc: they call
// recvmsg, open, read, tcgetattr, tcsetattr and, outside POSIX's list, isatty
// and strtoul.
void restore();

// The loader is about to stop by a signal, and it has continued.
void suspend();
void resume();

// What the loader installs on the host for the signal 'hs' where the program
// has the default action.
void (*defaultHandler(int hs))(int);

// execve of another macho-run in this process: the saved settings stay in a
// descriptor, which the new image gets (--terminal-fd). Returns it, or -1.
// execFailed() takes it back.
int prepareExec();
// The execve that prepareExec() was for has failed.
void execFailed();

} // namespace terminal

#endif // OSXCROSS_MACHO_RUN_SUPPORT_TERMINAL_SETTINGS_H
