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

// Call::Extras: extended attributes and pseudo terminals of the host for the C
// library (macho-runtime/include/mrun-extras.h). A negative result is -errno of
// Darwin.
#include "../../macho-runtime/include/mrun-extras.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/extended-attributes.h"
#include "syscalls/network/peer-credentials.h"
#include "syscalls/syscalls.h"

int64_t Syscalls::sysExtras(uint64_t op, uint64_t block) {
  uint64_t a[8];

  if (!machine.mem().read(block, a, sizeof a))
    return -darwin::BAD_ADDRESS;

#ifndef __linux__
  (void)op;
  return -darwin::NOT_SUPPORTED;
#else
  switch (op) {
  case EXTRAS_GETXATTR:
  case EXTRAS_SETXATTR:
  case EXTRAS_REMOVEXATTR:
  case EXTRAS_LISTXATTR:
    return xattrCall(machine, descriptors, op, a);

  case EXTRAS_PROC_ARGS:
    return processCalls.programArguments(a[0], a[1]);

  case EXTRAS_PEERCRED:
    return peerCredentials(machine, descriptors, (int)(int64_t)a[0], a[1]);

  case EXTRAS_FORK_COPIES:
    return 1; // a static program with an older runtime asks

  default:
    return terminals.serve(op, a);
  }
#endif
}
