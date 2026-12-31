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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ERRORS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ERRORS_H

// The errors of socket calls of the host that do not translate by their number
// alone. Defined in errors.cpp.

// The errno of Darwin for an error of a socket call of the host.
int socketError(int error);
int hostToDarwinError(int error);

// Whether an internet socket has no peer (getpeername fails with ENOTCONN). A
// socket of AF_UNIX loses its peer when that closes, and is not asked.
bool unconnected(int fd);

// errno is ECONNRESET of a Unix stream socket: Linux reports it when the peer
// closed with unread data. Darwin has no such error, a read gets the end of the
// stream and a write EPIPE.
bool unixStreamReset(int fd);
// Whether errno is the ECONNRESET of a write to a stream socket, for which
// Darwin reports EPIPE.
bool sendReset(int fd);
// Linux waits in a send to a datagram socket of the AF_UNIX family whose
// receiver is full (EAGAIN with MSG_DONTWAIT); Darwin fails with ENOBUFS, also
// without O_NONBLOCK. True for such a socket: send with MSG_DONTWAIT and report
// it so.
bool sendsNoWait(int fd);
// Whether a socket has not had a peer: a write to it fails with ENOTCONN on
// Darwin, not with EPIPE.
bool neverConnected(int fd);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ERRORS_H
