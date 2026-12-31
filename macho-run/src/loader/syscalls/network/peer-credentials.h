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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_PEER_CREDENTIALS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_PEER_CREDENTIALS_H

// The user and group of the other end of a socket.

#include <cstdint>

class Descriptors;
class Machine;

#ifdef __linux__
// getpeereid: local sockets only, as on Darwin. The two ids go to 'out'. A
// negative result is -errno of Darwin.
int64_t peerCredentials(Machine &machine, Descriptors &descriptors, int fd,
                        uint64_t out);
#endif

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_PEER_CREDENTIALS_H
