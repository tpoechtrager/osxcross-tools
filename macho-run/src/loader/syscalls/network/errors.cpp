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

// The errors of socket calls (errors.h).
#include "guest/darwin-errors.h"
#include "syscalls/network/errors.h"
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>

// Whether an internet socket has no peer (getpeername fails with ENOTCONN). A
// socket of AF_UNIX loses its peer when that closes, and is not asked.
bool unconnected(int fd) {
  sockaddr_storage ps;
  socklen_t pl = sizeof ps;

  if (getsockname(fd, (sockaddr *)&ps, &pl) != 0 ||
      (ps.ss_family != AF_INET && ps.ss_family != AF_INET6)) {
    return false;
  }

  pl = sizeof ps;
  return getpeername(fd, (sockaddr *)&ps, &pl) != 0 && errno == ENOTCONN;
}

// Whether an unconnected socket has not tried to connect yet: it has no port.
// One whose peer refused or reset the connection is unconnected to Linux as
// well, but keeps its port.
bool neverConnected(int fd) {
  sockaddr_storage ss;
  socklen_t sl = sizeof ss;

  if (!unconnected(fd) || getsockname(fd, (sockaddr *)&ss, &sl) != 0)
    return false;

  return ss.ss_family == AF_INET6 ? !((sockaddr_in6 *)&ss)->sin6_port
                                  : !((sockaddr_in *)&ss)->sin_port;
}

// The errno values of Darwin for the errors of the host's network calls.
int hostToDarwinError(int e) {
#ifndef __APPLE__
  switch (e) {
  case EAGAIN:
    return darwin::WOULD_BLOCK;
  case EINPROGRESS:
    return darwin::IN_PROGRESS;
  case EALREADY:
    return darwin::ALREADY_IN_PROGRESS;
  case ENOTSOCK:
    return darwin::NOT_SOCKET;
  case EDESTADDRREQ:
    return darwin::NO_DESTINATION_ADDRESS;
  case EMSGSIZE:
    return darwin::MESSAGE_TOO_LONG;
  case EPROTOTYPE:
    return darwin::WRONG_PROTOCOL_TYPE;
  case ENOPROTOOPT:
    return darwin::NO_PROTOCOL_OPTION;
  case EPROTONOSUPPORT:
    return darwin::PROTOCOL_NOT_SUPPORTED;
  case ESOCKTNOSUPPORT:
    return darwin::SOCKET_TYPE_NOT_SUPPORTED;
  case EOPNOTSUPP:
    return darwin::NOT_SUPPORTED_ON_SOCKET;
  case EPFNOSUPPORT:
    return darwin::PROTOCOL_FAMILY_NOT_SUPPORTED;
  case EAFNOSUPPORT:
    return darwin::ADDRESS_FAMILY_NOT_SUPPORTED;
  case EADDRINUSE:
    return darwin::ADDRESS_IN_USE;
  case EADDRNOTAVAIL:
    return darwin::ADDRESS_NOT_AVAILABLE;
  case ENETDOWN:
    return darwin::NETWORK_DOWN;
  case ENETUNREACH:
    return darwin::NETWORK_UNREACHABLE;
  case ENETRESET:
    return darwin::NETWORK_RESET;
  case ECONNABORTED:
    return darwin::CONNECTION_ABORTED;
  case ECONNRESET:
    return darwin::CONNECTION_RESET;
  case ENOBUFS:
    return darwin::NO_BUFFER_SPACE;
  case EISCONN:
    return darwin::ALREADY_CONNECTED;
  case ENOTCONN:
    return darwin::NOT_CONNECTED;
  case ESHUTDOWN:
    return darwin::SOCKET_SHUT_DOWN;
  case ETOOMANYREFS:
    return darwin::TOO_MANY_REFERENCES;
  case ETIMEDOUT:
    return darwin::TIMED_OUT;
  case ECONNREFUSED:
    return darwin::CONNECTION_REFUSED;
  case EHOSTDOWN:
    return darwin::HOST_DOWN;
  case EHOSTUNREACH:
    return darwin::HOST_UNREACHABLE;
  case EPROTO:
    return darwin::PROTOCOL_ERROR;
  case ENOSYS:
    return darwin::NOT_IMPLEMENTED;
  case EDEADLK:
    return darwin::DEADLOCK;
  }
#endif
  return fileError(e);
}

int socketError(int error) { return hostToDarwinError(error); }

bool sendsNoWait(int fd) {
#ifdef __linux__
  int type = 0, domain = 0;
  socklen_t len = sizeof type;

  return getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0 &&
         type == SOCK_DGRAM &&
         getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &len) == 0 &&
         domain == AF_UNIX;
#else
  (void)fd;
  return false;
#endif
}

bool sendReset(int fd) {
  if (errno != ECONNRESET)
    return false;

  int type = 0;
  socklen_t tl = sizeof type;
  bool reset = getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl) == 0 &&
               type == SOCK_STREAM;
  errno = ECONNRESET;
  return reset;
}

bool unixStreamReset(int fd) {
  if (errno != ECONNRESET)
    return false;

  sockaddr_storage ss;
  socklen_t sl = sizeof ss;
  int type = 0;
  socklen_t tl = sizeof type;
  bool reset = getsockname(fd, (sockaddr *)&ss, &sl) == 0 &&
               ss.ss_family == AF_UNIX &&
               getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl) == 0 &&
               type == SOCK_STREAM;
  errno = ECONNRESET;
  return reset;
}
