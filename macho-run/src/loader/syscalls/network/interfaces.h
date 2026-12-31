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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_INTERFACES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_INTERFACES_H

#include <cstdint>

class Memory;

// The network interfaces of the host for getifaddrs: records of
// InterfaceRecordSize bytes in Darwin's layouts (struct record in
// macho-runtime/libc/net/interfaces.c). Writes them to 'buf' when 'size' bytes
// are enough, and returns the size they need, or -errno of Darwin.
int64_t hostInterfaces(Memory &mem, uint64_t buf, uint64_t size);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_INTERFACES_H
