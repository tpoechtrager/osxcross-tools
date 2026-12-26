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

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cerrno>
#include <chrono>
#include <cstring>

#include <winsock2.h>
#include <ws2tcpip.h>

#include "common/base/platform/windows-error.h"

namespace platform {

namespace {

typedef std::chrono::steady_clock Clock;

Clock::time_point getDeadline(int timeoutMilliseconds) {
  return Clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
}

// Starts Winsock once.
bool startWinsock() {
  static const bool Started = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  return Started;
}

std::string getSocketError() {
  const int error = windows::getErrno(static_cast<unsigned long>(
      WSAGetLastError()));
  const std::string text = windows::getErrorText(error);
  return text.empty() ? "network error" : text;
}

// Waits until the socket can be read or written; false on timeout, also if it
// is ready then: a connection that always is must not go on forever. A failed
// connection shows as an exception.
bool waitFor(SOCKET socket, bool write, Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::microseconds>(
      deadline - Clock::now());
  const long long micro = left.count();

  if (micro <= 0)
    return false;

  timeval timeout;
  timeout.tv_sec = static_cast<long>(micro / 1000000);
  timeout.tv_usec = static_cast<long>(micro % 1000000);
  fd_set set, errors;
  FD_ZERO(&set);
  FD_ZERO(&errors);
  FD_SET(socket, &set);
  FD_SET(socket, &errors);
  const int count = select(0, write ? nullptr : &set, write ? &set : nullptr,
                           write ? &errors : nullptr, &timeout);
  return count > 0;
}

} // unnamed namespace

Connection::Connection() : handle(-1) {}

Connection::~Connection() {
  if (handle != -1)
    closesocket(static_cast<SOCKET>(handle));
}

IoResult connect(const std::string &host, const std::string &port,
                 int timeoutMilliseconds, Connection &connection,
                 std::string &error) {
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);

  if (!startWinsock()) {
    error = host + ": cannot start Winsock";
    return IO_FAILED;
  }

  addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo *addresses = nullptr;
  const int status = getaddrinfo(host.c_str(), port.c_str(), &hints,
                                 &addresses);

  if (status != 0) {
    error = host + ": " + gai_strerrorA(status);
    return IO_FAILED;
  }

  IoResult result = IO_FAILED;
  error = host + ": cannot connect";
  int left = 0;

  for (addrinfo *address = addresses; address; address = address->ai_next)
    ++left;

  for (addrinfo *address = addresses; address;
       address = address->ai_next, --left) {
    const SOCKET fd = ::socket(address->ai_family, address->ai_socktype,
                               address->ai_protocol);

    if (fd == INVALID_SOCKET)
      continue;

    u_long nonBlocking = 1;

    if (ioctlsocket(fd, FIONBIO, &nonBlocking) != 0) {
      closesocket(fd);
      continue;
    }

    int connected = ::connect(fd, address->ai_addr,
                              static_cast<int>(address->ai_addrlen));

    if (connected != 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
      // Each address gets its share of the time that is left, so that one
      // that does not answer leaves some for the others.
      const Clock::time_point attempt = getDeadline(static_cast<int>(
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline -
                                                                Clock::now())
              .count() /
          left));

      if (!waitFor(fd, /*write=*/true, attempt)) {
        // A failed connection is reported as an exception: the time is
        // not over then.
        const bool timedOut = Clock::now() >= attempt;
        closesocket(fd);

        if (timedOut) {
          result = IO_TIMED_OUT;
          error = host + ": connection timed out";
        }

        continue;
      }

      int value = 0;
      int size = sizeof(value);
      connected = getsockopt(fd, SOL_SOCKET, SO_ERROR,
                             reinterpret_cast<char *>(&value), &size) == 0 &&
                          value == 0
                      ? 0
                      : -1;
    }

    if (connected == 0) {
      connection.handle = static_cast<intptr_t>(fd);
      result = IO_OK;
      break;
    }

    closesocket(fd);
  }

  freeaddrinfo(addresses);
  return result;
}

IoResult sendAll(Connection &connection, const std::string &data,
                 int timeoutMilliseconds, std::string &error) {
  const SOCKET fd = static_cast<SOCKET>(connection.handle);
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);
  size_t sent = 0;

  while (sent < data.size()) {
    if (!waitFor(fd, /*write=*/true, deadline)) {
      if (Clock::now() >= deadline)
        return IO_TIMED_OUT;

      error = getSocketError();
      return IO_FAILED;
    }

    const int count = send(fd, data.data() + sent,
                           static_cast<int>(data.size() - sent), 0);

    if (count < 0) {
      if (WSAGetLastError() == WSAEWOULDBLOCK ||
          WSAGetLastError() == WSAEINTR)
        continue;

      error = getSocketError();
      return IO_FAILED;
    }

    sent += static_cast<size_t>(count);
  }

  return IO_OK;
}

IoResult receive(Connection &connection, char *buffer, size_t size,
                 size_t &count, int timeoutMilliseconds, std::string &error) {
  const SOCKET fd = static_cast<SOCKET>(connection.handle);
  const Clock::time_point deadline = getDeadline(timeoutMilliseconds);

  for (;;) {
    if (!waitFor(fd, /*write=*/false, deadline))
      return IO_TIMED_OUT;

    const int received = recv(fd, buffer, static_cast<int>(size), 0);

    if (received < 0) {
      if (WSAGetLastError() == WSAEWOULDBLOCK ||
          WSAGetLastError() == WSAEINTR)
        continue;

      error = getSocketError();
      return IO_FAILED;
    }

    count = static_cast<size_t>(received);
    return IO_OK;
  }
}

} // namespace platform
