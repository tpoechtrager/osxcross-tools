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

// Sockets, readiness, ioctl and name resolution: Call::NET.
//
// The program's sockets are host sockets, as its files are host files. The
// runtime passes the operation and a block of eight 64-bit words (the
// arguments, widened) that holds what the Darwin function got. The files of
// this directory convert the parts that differ between Darwin and the host:
// struct sockaddr (with sa_len, AF_INET6 is 30), msghdr and cmsghdr
// (SCM_RIGHTS), the numbers of options and flags, the errno values, struct
// pollfd events, addrinfo. This one has the dispatch and the calls on the
// socket itself.
//
// A negative result is -errno of Darwin, or -NET_RETRY when a handler with
// SA_RESTART interrupted the call and the runtime has to call again
// (macho-runtime/include/mrunnet.h).
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "syscalls/blocking.h"
#include "syscalls/network/interfaces.h"
#include "syscalls/network/network-call.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cerrno>
#include <set>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

int hostSocket(int domain, int type, int protocol) {
#ifdef SOCK_CLOEXEC
  return socket(domain, type | SOCK_CLOEXEC, protocol);
#else
  int fd = socket(domain, type, protocol);

  if (fd >= 0)
    fcntl(fd, F_SETFD, FD_CLOEXEC);

  return fd;
#endif
}

} // namespace

int64_t NetCall::run(NetOp op) {
  int fd = (int)(int32_t)a[0];

  switch (op) {
  case NetOp::SOCKET:
    return doSocket();
  case NetOp::SOCKET_PAIR:
    return doSocketPair();
  case NetOp::POLL:
    return doPoll();
  case NetOp::FD_TABLE_SIZE:
    return fdTableSize();
  case NetOp::GET_ADDR_INFO:
    return doGetAddrInfo();
  case NetOp::GET_NAME_INFO:
    return doGetNameInfo();
  case NetOp::INTERFACES:
    return hostInterfaces(mem, a[0], a[1]);
  default:
    break;
  }

  if (!known(fd))
    return -darwin::BAD_DESCRIPTOR;

  switch (op) {
  case NetOp::BIND:
    return doBind();
  case NetOp::LISTEN:
    return listen(fd, (int)(int32_t)a[1]) == 0 ? 0 : fail(errno);
  case NetOp::ACCEPT:
    return doAccept();
  case NetOp::CONNECT:
    return doConnect();
  case NetOp::SEND_TO:
    return doSendTo();
  case NetOp::RECV_FROM:
    return doRecvFrom();
  case NetOp::SEND_MSG:
    return doSendMsg();
  case NetOp::RECV_MSG:
    return doRecvMsg();
  case NetOp::SHUTDOWN:
    return doShutdown();
  case NetOp::GET_SOCK_NAME:
    return doName(false);
  case NetOp::GET_PEER_NAME:
    return doName(true);
  case NetOp::SET_SOCK_OPT:
    return doSetOpt();
  case NetOp::GET_SOCK_OPT:
    return doGetOpt();
  case NetOp::IOCTL:
    return doIoctl();
  default:
    return -darwin::INVALID_ARGUMENT;
  }
}

int64_t NetCall::fdTableSize() const {
  // The size of the descriptor table on Darwin: 25 entries, doubled from 50
  // whenever a descriptor does not fit.
  const std::set<int> &files = descriptors.opened();
  int top = files.empty() ? 2 : std::max(2, *files.rbegin());
  int size = 25;

  while (size <= top)
    size = size < 50 ? 50 : size * 2;

  return size;
}

// bind(fd, addr, addrlen)
int64_t NetCall::doBind() {
  const int fd = (int)(int32_t)a[0];
  sockaddr_storage ss;
  socklen_t hl;

#ifdef SO_DOMAIN
  uint8_t fam = 0;
  // The family of the address has to be the one of the socket, whatever its
  // length.
  int domain = 0;
  socklen_t dl = sizeof domain;

  if (a[2] >= 2 && mem.read(a[1] + 1, &fam, 1) &&
      getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &dl) == 0 &&
      hostFamily(fam) != domain) {
    return -darwin::ADDRESS_FAMILY_NOT_SUPPORTED;
  }
#endif

  int64_t r = loadAddr(a[1], a[2], ss, hl);

  if (r < 0)
    return r;

  return bind(fd, (sockaddr *)&ss, hl) == 0 ? 0 : fail(errno);
}

// shutdown(fd, how): 0 the read side, 1 the write side, 2 both
int64_t NetCall::doShutdown() {
  const int fd = (int)(int32_t)a[0];
  int how = (int)(int32_t)a[1];

  if (how < 0 || how > 2)
    return -darwin::INVALID_ARGUMENT;

#ifdef __APPLE__
  return shutdown(fd, how) != 0 ? fail(errno) : 0;
#else
  // Linux accepts the shutdown of an unconnected TCP socket in part
  // (ENOTCONN, but later reads see the end of the stream).
  if (unconnected(fd))
    return -darwin::NOT_CONNECTED;

  // Darwin refuses a side that is shut already, and a read side that the
  // peer's FIN has shut. Linux accepts every shutdown of a connected socket.
  int need = how == 0 ? 1 : how == 1 ? 2 : 3;
  int have = descriptors.shutSidesOf(fd);

  if (!(have & 1) && peerClosed(fd)) {
    // A peer of AF_UNIX that closed shuts both sides; one that only shut its
    // write side does not.
    have |= unixSocket(fd) && hungUp(fd) ? 3 : 1;
  }

  if (have & need)
    return -darwin::NOT_CONNECTED;

  if (shutdown(fd, how) != 0)
    return fail(errno);

  descriptors.setShutSides(fd, have | need);
  return 0;
#endif
}

// socket(domain, type, protocol)
int64_t NetCall::doSocket() {
  int family = hostFamily((int)(int32_t)a[0]);
  int type = (int)(int32_t)a[1];

  if (family < 0 || family == AF_UNSPEC)
    return -darwin::ADDRESS_FAMILY_NOT_SUPPORTED;

  int proto = (int)(int32_t)a[2];

  if (type < 1 || type > 5)
    return -darwin::PROTOCOL_NOT_SUPPORTED;

  // Darwin has no sequenced packets or reliable datagrams on AF_UNIX and no
  // protocol numbers there, and tells apart a protocol that does not fit the
  // type (EPROTOTYPE) from one it does not know.
  if (family == AF_UNIX && (type > 3 || proto))
    return -darwin::PROTOCOL_NOT_SUPPORTED;

  if ((family == AF_INET || family == AF_INET6) &&
      ((type == SOCK_DGRAM && proto == IPPROTO_TCP) ||
       (type == SOCK_STREAM && proto == IPPROTO_UDP))) {
    return -darwin::WRONG_PROTOCOL_TYPE;
  }

  int fd = hostSocket(family, type, proto);

  if (fd < 0)
    return fail(errno);

  adopt(fd);
  return fd;
}

// socketpair(domain, type, protocol, sv)
int64_t NetCall::doSocketPair() {
  int family = hostFamily((int)(int32_t)a[0]);
  int type = (int)(int32_t)a[1];

  if (family != AF_UNIX) // the only family Darwin has a socket pair for
    return -darwin::NOT_SUPPORTED_ON_SOCKET;

  if (type < 1 || type > 5)
    return -darwin::INVALID_ARGUMENT;

  int sv[2];
#ifdef SOCK_CLOEXEC
  int rc = socketpair(family, type | SOCK_CLOEXEC, (int)(int32_t)a[2], sv);
#else
  int rc = socketpair(family, type, (int)(int32_t)a[2], sv);

  if (rc == 0) {
    fcntl(sv[0], F_SETFD, FD_CLOEXEC);
    fcntl(sv[1], F_SETFD, FD_CLOEXEC);
  }
#endif

  if (rc < 0)
    return fail(errno);

  int32_t out[2] = {sv[0], sv[1]};

  if (!mem.store(a[3], out, 8)) {
    close(sv[0]);
    close(sv[1]);
    return -darwin::BAD_ADDRESS;
  }

  adopt(sv[0]);
  adopt(sv[1]);
  return 0;
}

// accept(fd, addr, addrlenp)
int64_t NetCall::doAccept() {
  int fd = (int)(int32_t)a[0];

  calls.beforeTransfer(fd, false, 0);

  sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int nfd;

  Signals::FdWait closable(calls.signals(), fd);

  if (int64_t g = blockingCall(machine, true, nfd, [&] {
#ifdef __linux__
        return accept4(fd, (sockaddr *)&ss, &len, SOCK_CLOEXEC);
#else
        return accept(fd, (sockaddr *)&ss, &len);
#endif
      })) {
    return g;
  }

#ifndef __linux__
  if (nfd >= 0)
    fcntl(nfd, F_SETFD, FD_CLOEXEC);
#endif

  if (nfd < 0)
    return fail(closable.closed() ? ECONNABORTED : errno);

  int64_t r = storeAddr(a[1], a[2], (sockaddr *)&ss, len);

  if (r < 0) {
    close(nfd);
    return r;
  }

  // Darwin's accepted socket inherits O_NONBLOCK of the listening socket,
  // Linux's does not.
  int lf = fcntl(fd, F_GETFL);

  if (lf >= 0 && (lf & O_NONBLOCK))
    fcntl(nfd, F_SETFL, fcntl(nfd, F_GETFL) | O_NONBLOCK);

  adopt(nfd);

  // As on Darwin, it inherits SO_NOSIGPIPE.
  if (descriptors.hasNoSigpipe(fd))
    descriptors.setNoSigpipe(nfd, true);

  return nfd;
}

// connect(fd, addr, addrlen)
int64_t NetCall::doConnect() {
  sockaddr_storage ss;
  socklen_t hl;
  int64_t r = loadAddr(a[1], a[2], ss, hl);

  if (r < 0)
    return r;

  int rc;
  const int fl = fcntl((int)(int32_t)a[0], F_GETFL);

  // EINTR of a socket that does not block would tell the program that the
  // connection is on its way.
  if (fl >= 0 && (fl & O_NONBLOCK)) {
    return connect((int)(int32_t)a[0], (sockaddr *)&ss, hl) == 0 ? 0
                                                                 : fail(errno);
  }

  if (int64_t g = blockingCall(machine, false, rc, [&] {
        return connect((int)(int32_t)a[0], (sockaddr *)&ss, hl);
      })) {
    return g;
  }

  return rc == 0 ? 0 : fail(errno);
}

// getsockname(fd, addr, addrlenp), and getpeername with 'peer'.
int64_t NetCall::doName(bool peer) {
  sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int rc = peer ? getpeername((int)(int32_t)a[0], (sockaddr *)&ss, &len)
                : getsockname((int)(int32_t)a[0], (sockaddr *)&ss, &len);

  if (rc < 0)
    return fail(errno);

  return storeAddr(a[1], a[2], (sockaddr *)&ss, len);
}

// ioctl(fd, request, argp): 0 FIONBIO (argp points to an int), 1 FIONREAD, 2
// SIOCATMARK.
int64_t NetCall::doIoctl() {
  int fd = (int)(int32_t)a[0];
  int32_t v = 0;

  if (a[1] == 0) {
    if (!mem.read(a[2], &v, 4))
      return -darwin::BAD_ADDRESS;

    int fl = fcntl(fd, F_GETFL);

    if (fl < 0)
      return fail(errno);

    fl = v ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK);
    return fcntl(fd, F_SETFL, fl) == 0 ? 0 : fail(errno);
  }

  if (ioctl(fd, a[1] == 2 ? SIOCATMARK : FIONREAD, &v) < 0)
    return fail(errno);

  return mem.store(a[2], &v, 4) ? 0 : -darwin::BAD_ADDRESS;
}

// The operation 'op' with the eight words at 'block'.
void Syscalls::sysNet(uint64_t op, uint64_t block) {
  uint64_t a[8];

  if (!machine.mem().read(block, a, sizeof a)) {
    machine.setRet(-darwin::BAD_ADDRESS);
    return;
  }

  NetCall call(machine, *this, descriptors, a);
  const NetOp kind = static_cast<NetOp>(op);
  const int64_t r = call.run(kind);

  if (r > 0 && (kind == NetOp::SEND_TO || kind == NetOp::SEND_MSG))
    kqueues.wrote((int)(int32_t)a[0]);

  machine.setRet(r);
}
