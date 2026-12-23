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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_NET_H
#define OSXCROSS_COMMON_BASE_PLATFORM_NET_H

// The part of platform::connect() after the name resolution, for POSIX.

#include <netdb.h>

#include <string>

#include "common/base/platform/platform.h"

namespace platform {

// Tries the addresses in their order until one connects. Each attempt gets
// the time that is left, divided by the number of addresses not tried yet.
// 'host' is only for 'error', which is as for connect().
IoResult connectAddresses(const std::string &host, const addrinfo *addresses,
                          int timeoutMilliseconds, Connection &connection,
                          std::string &error);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_NET_H
