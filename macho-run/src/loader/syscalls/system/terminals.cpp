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

// Call::TERMINAL_INFO: whether a guest descriptor is a terminal of the host.
#include "core/machine.h"
#include "syscalls/syscalls.h"
#include <sys/ioctl.h>
#include <unistd.h>

// Call::TERMINAL_INFO(fd): -1 when FD is not a host descriptor of the guest
// (standard input, output, error or a file that the program opened) or not a
// terminal. Else the window size of the host terminal, rows in the high 16 bits
// and columns in the low 16 bits. A terminal that does not report a size gets
// 24 rows and 80 columns.
void Syscalls::sysTerminalInfo(uint64_t fd) {
  // 'fd' is unsigned here: also a negative number must be in the table
  if (fd > 2 && !descriptors.opened().count((int)fd)) {
    machine.setRet(-1);
    return;
  }

  if (!isatty((int)fd)) {
    machine.setRet(-1);
    return;
  }

  winsize ws;
  unsigned rows = 24, cols = 80;

  if (ioctl((int)fd, TIOCGWINSZ, &ws) == 0 && ws.ws_row && ws.ws_col) {
    rows = ws.ws_row;
    cols = ws.ws_col;
  }

  machine.setRet((int64_t)(rows << 16 | cols));
}
