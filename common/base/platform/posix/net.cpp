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

#include "common/base/platform/net.h"

#include <cerrno>
#include <chrono>
#include <cstring>

#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace platform {

namespace {

typedef std::chrono::steady_clock Clock;

Clock::time_point getDeadline(int timeoutMilliseconds) {
  return Clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
}

// The milliseconds until 'deadline' for poll(), at least 0.
int remaining(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
      deadline - Clock::now());
  return left.count() > 0 ? static_cast<int>(left.count()) : 0;
}

// Waits until 'fd' is ready for 'events'; false on timeout, also if 'fd' is
// ready then: a connection that always is must not go on forever.
bool waitFor(int fd, short events, Clock::time_point deadline) {
  while (Clock::now() < deadline) {
    pollfd entry;
    entry.fd = fd;
    entry.events = events;
    entry.revents = 0;
    const int count = poll(&entry, 1, remaining(deadline));

    if (count > 0)
      return true;

    if (count == 0 || errno != EINTR)
      return false;
  }

  return false;
}

} // unnamed namespace

Connection::Connection() : handle(-1) {}

Connection::~Connection() {
  if (handle >= 0)
    close(static_cast<int>(handle));
}

IoResult connectAddresses(const std::string &host, const addrinfo *addresses,
                          int timeoutMilliseconds, Connection &connection,
                          std::string &error) {
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);
  int left = 0;

  for (const addrinfo *address = addresses; address; address = address->ai_next)
    ++left;

  IoResult result = IO_FAILED;
  error = host + ": cannot connect";

  for (const addrinfo *address = addresses; address;
       address = address->ai_next, --left) {
    const int fd = ::socket(address->ai_family, address->ai_socktype,
                            address->ai_protocol);

    if (fd < 0)
      continue;

    if (fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) {
      close(fd);
      continue;
    }

    int connected = ::connect(fd, address->ai_addr, address->ai_addrlen);

    if (connected < 0 && errno == EINPROGRESS) {
      // Each address gets its share of the time that is left, so that one
      // that does not answer, such as a broken IPv6 route, leaves some for
      // the others.
      if (!waitFor(fd, POLLOUT, getDeadline(remaining(deadline) / left))) {
        close(fd);
        result = IO_TIMED_OUT;
        error = host + ": connection timed out";
        continue;
      }

      int value = 0;
      socklen_t size = sizeof(value);
      connected = getsockopt(fd, SOL_SOCKET, SO_ERROR, &value, &size) == 0 &&
                          value == 0
                      ? 0
                      : -1;
    }

    if (connected == 0) {
      connection.handle = fd;
      return IO_OK;
    }

    close(fd);
  }

  return result;
}

IoResult connect(const std::string &host, const std::string &port,
                 int timeoutMilliseconds, Connection &connection,
                 std::string &error) {
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);
  addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo *addresses = nullptr;
  const int status = getaddrinfo(host.c_str(), port.c_str(), &hints,
                                 &addresses);

  if (status != 0) {
    error = host + ": " + gai_strerror(status);
    return IO_FAILED;
  }

  const IoResult result = connectAddresses(host, addresses,
                                           remaining(deadline), connection,
                                           error);
  freeaddrinfo(addresses);
  return result;
}

IoResult sendAll(Connection &connection, const std::string &data,
                 int timeoutMilliseconds, std::string &error) {
  const int fd = static_cast<int>(connection.handle);
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#ifdef MSG_NOSIGNAL
  const int flags = MSG_NOSIGNAL;
#else
  const int flags = 0;
#endif
  size_t sent = 0;

  while (sent < data.size()) {
    if (!waitFor(fd, POLLOUT, deadline))
      return IO_TIMED_OUT;

    const ssize_t count =
        send(fd, data.data() + sent, data.size() - sent, flags);

    if (count < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        continue;

      error = strerror(errno);
      return IO_FAILED;
    }

    sent += static_cast<size_t>(count);
  }

  return IO_OK;
}

IoResult receive(Connection &connection, char *buffer, size_t size,
                 size_t &count, int timeoutMilliseconds, std::string &error) {
  const int fd = static_cast<int>(connection.handle);
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);

  for (;;) {
    if (!waitFor(fd, POLLIN, deadline))
      return IO_TIMED_OUT;

    const ssize_t received = recv(fd, buffer, size, 0);

    if (received < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        continue;

      error = strerror(errno);
      return IO_FAILED;
    }

    count = static_cast<size_t>(received);
    return IO_OK;
  }
}

} // namespace platform
