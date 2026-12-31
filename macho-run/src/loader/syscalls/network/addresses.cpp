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

// The conversion of socket addresses (addresses.h).

#include "guest/darwin-errors.h"
#include "support/path.h"
#include "syscalls/network/addresses.h"
#include "syscalls/network/network-call.h"
#include <cstddef>
#include <cstring>
#include <netinet/in.h>
#include <sys/un.h>

int hostFamily(int darwin) {
  switch (darwin) {
  case DARWIN_AF_UNSPEC:
    return AF_UNSPEC;
  case DARWIN_AF_UNIX:
    return AF_UNIX;
  case DARWIN_AF_INET:
    return AF_INET;
  case DARWIN_AF_INET6:
    return AF_INET6;
  }

  return -1;
}

int darwinFamily(int host) {
  switch (host) {
  case AF_UNSPEC:
    return DARWIN_AF_UNSPEC;
  case AF_UNIX:
    return DARWIN_AF_UNIX;
  case AF_INET:
    return DARWIN_AF_INET;
  case AF_INET6:
    return DARWIN_AF_INET6;
  }

  return -1;
}

// A struct sockaddr of Darwin: u8 sa_len, u8 sa_family. Returns 0 or the Darwin
// errno.
int toHostAddr(const uint8_t *g, size_t len, sockaddr_storage &ss,
               socklen_t &hostLen) {
  memset(&ss, 0, sizeof ss);

  if (len < 2)
    return darwin::INVALID_ARGUMENT;

  switch (g[1]) {
  case DARWIN_AF_INET: {
    if (len < 8)
      return darwin::INVALID_ARGUMENT;

    sockaddr_in *in = (sockaddr_in *)&ss;
    in->sin_family = AF_INET;
    memcpy(&in->sin_port, g + 2, 2);
    memcpy(&in->sin_addr, g + 4, 4);
    hostLen = sizeof(sockaddr_in);
    return 0;
  }

  case DARWIN_AF_INET6: {
    if (len < 24)
      return darwin::INVALID_ARGUMENT;

    sockaddr_in6 *in6 = (sockaddr_in6 *)&ss;
    in6->sin6_family = AF_INET6;
    memcpy(&in6->sin6_port, g + 2, 2);
    memcpy(&in6->sin6_flowinfo, g + 4, 4);
    memcpy(&in6->sin6_addr, g + 8, 16);

    if (len >= 28)
      memcpy(&in6->sin6_scope_id, g + 24, 4);

    hostLen = sizeof(sockaddr_in6);
    return 0;
  }

  case DARWIN_AF_UNIX: {
    sockaddr_un *un = (sockaddr_un *)&ss;
    size_t max =
        len - 2 < sizeof(un->sun_path) - 1 ? len - 2 : sizeof(un->sun_path) - 1;
    size_t n = 0;

    while (n < max && g[2 + n])
      n++;

    const std::string path = hostPath(std::string((const char *)g + 2, n));

    un->sun_family = AF_UNIX;
    n = path.size();
    memcpy(un->sun_path, path.data(), n);
    hostLen = (socklen_t)(offsetof(sockaddr_un, sun_path) + n + (n ? 1 : 0));
    return 0;
  }

  case DARWIN_AF_UNSPEC:
    ss.ss_family = AF_UNSPEC;
    hostLen = sizeof(sockaddr);
    return 0;
  }

  return darwin::ADDRESS_FAMILY_NOT_SUPPORTED;
}

// The Darwin form of a host address. Empty when the family is not one the
// program knows.
std::vector<uint8_t> toGuestAddr(const sockaddr *sa, socklen_t len) {
  std::vector<uint8_t> out;

  if (len < 2)
    return out;

  switch (sa->sa_family) {
  case AF_INET: {
    const sockaddr_in *in = (const sockaddr_in *)sa;
    out.assign(16, 0);
    out[0] = 16;
    out[1] = DARWIN_AF_INET;
    memcpy(&out[2], &in->sin_port, 2);
    memcpy(&out[4], &in->sin_addr, 4);
    break;
  }

  case AF_INET6: {
    const sockaddr_in6 *in6 = (const sockaddr_in6 *)sa;
    out.assign(28, 0);
    out[0] = 28;
    out[1] = DARWIN_AF_INET6;
    memcpy(&out[2], &in6->sin6_port, 2);
    memcpy(&out[4], &in6->sin6_flowinfo, 4);
    memcpy(&out[8], &in6->sin6_addr, 16);
    memcpy(&out[24], &in6->sin6_scope_id, 4);
    break;
  }

  case AF_UNIX: {
    const sockaddr_un *un = (const sockaddr_un *)sa;
    size_t off = offsetof(sockaddr_un, sun_path);
    size_t room = len > off ? len - off : 0;
    size_t n = 0;

    while (n < room && n < 103 && un->sun_path[n])
      n++;

    out.assign(2 + n + 1, 0);
    out[0] = (uint8_t)out.size();
    out[1] = DARWIN_AF_UNIX;
    memcpy(&out[2], un->sun_path, n);
    break;
  }
  }

  return out;
}
