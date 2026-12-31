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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ADDRESSES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ADDRESSES_H

// struct sockaddr and the address families of Darwin and the host.

#include <string>
#include <vector>
#include <cstdint>
#include <sys/socket.h>

int hostFamily(int darwin);
int darwinFamily(int host);
// A struct sockaddr of Darwin: u8 sa_len, u8 sa_family. Returns 0 or the Darwin
// errno.
int toHostAddr(const uint8_t *g, size_t len, sockaddr_storage &ss,
               socklen_t &hostLen);
// The Darwin form of a host address. Empty when the family is not one the
// program knows.
std::vector<uint8_t> toGuestAddr(const sockaddr *sa, socklen_t len);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_ADDRESSES_H
