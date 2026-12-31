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

#include "debugger/gdb-connection.h"
#include "support/color.h"
#include "support/error.h"
#include "support/own-descriptors.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

void GdbConnection::waitForDebugger(int &port) {
  // Not inherited by the programs that the guest starts (fcntl: macOS has no
  // SOCK_CLOEXEC).
  listenFd = loaderFd(socket(AF_INET, SOCK_STREAM, 0));

  if (listenFd < 0)
    throw Fail(2, std::string("--gdb: socket: ") + strerror(errno));

  fcntl(listenFd, F_SETFD, FD_CLOEXEC);

  int one = 1;
  setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in sa = {};
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  if (bind(listenFd, (sockaddr *)&sa, sizeof sa) != 0 ||
      listen(listenFd, 1) != 0) {
    throw Fail(2, fmt("--gdb: cannot listen on 127.0.0.1:%d: %s", port,
                      strerror(errno)));
  }

  socklen_t len = sizeof sa;
  getsockname(listenFd, (sockaddr *)&sa, &len);
  port = ntohs(sa.sin_port);
  fprintf(stderr, "%s waiting for a debugger on 127.0.0.1:%d\n",
          color::Style().note("macho-run:").c_str(), port);
  fflush(stderr);

  do {
    fd = accept(listenFd, nullptr, nullptr);
  } while (fd < 0 && errno == EINTR);

  fd = loaderFd(fd);
  close(listenFd);
  listenFd = -1;

  if (fd < 0)
    throw Fail(2, std::string("--gdb: accept: ") + strerror(errno));

  fcntl(fd, F_SETFD, FD_CLOEXEC);
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

void GdbConnection::closeSockets() {
  if (fd >= 0) {
    close(fd);
    fd = -1;
  }

  if (listenFd >= 0) {
    close(listenFd);
    listenFd = -1;
  }
}

GdbConnection::Poll GdbConnection::pollByte(char &c) {
  pollfd p = {fd, POLLIN, 0};

  if (fd < 0 || poll(&p, 1, 0) != 1 || !(p.revents & POLLIN))
    return Poll::NOTHING;

  return recv(fd, &c, 1, 0) == 1 ? Poll::BYTE : Poll::GONE;
}

// Reads one packet. Acks, and 0x03 while the program is stopped, are skipped.
// False: the connection is gone.
bool GdbConnection::readPacket(std::string &out) {
  enum { IDLE, BODY, SUM1, SUM2 } st = IDLE;
  std::string body;
  bool esc = false;

  for (;;) {
    char c;
    ssize_t n = recv(fd, &c, 1, 0);

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      return false;

    switch (st) {
    case IDLE:
      if (c == '$') {
        st = BODY;
        body.clear();
      }

      break;

    case BODY:
      if (c == '#') {
        st = SUM1;
      } else if (esc) {
        body += (char)(c ^ 0x20);
        esc = false;
      } else if (c == '}') {
        esc = true;
      } else {
        body += c;
      }

      break;

    case SUM1:
      st = SUM2;
      break;

    case SUM2:
      if (!noAck) {
        ssize_t w = ::send(fd, "+", 1, 0);
        (void)w;
      }

      out = body;
      return true;
    }
  }
}

void GdbConnection::send(const std::string &payload) {
  if (fd < 0)
    return;

  std::string pkt = "$";
  unsigned sum = 0;

  for (char c : payload) {
    if (c == '$' || c == '#' || c == '}' || c == '*') {
      pkt += '}';
      pkt += (char)(c ^ 0x20);
      sum += (uint8_t)'}' + (uint8_t)(c ^ 0x20);
    } else {
      pkt += c;
      sum += (uint8_t)c;
    }
  }

  pkt += fmt("#%02x", sum & 0xff);

  for (int tries = 0; tries < 3; tries++) {
    size_t off = 0;

    while (off < pkt.size()) {
      // the loader ignores SIGPIPE
      ssize_t w = ::send(fd, pkt.data() + off, pkt.size() - off, 0);

      if (w < 0 && errno == EINTR)
        continue;

      if (w <= 0) {
        closeSockets();
        return;
      }

      off += (size_t)w;
    }

    if (noAck)
      return;

    char c = 0;

    while (recv(fd, &c, 1, 0) == 1 && c != '+' && c != '-') {
    }

    if (c != '-')
      return;
  }
}
