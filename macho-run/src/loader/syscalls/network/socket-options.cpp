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

// getsockopt and setsockopt.
// IPV6_RECVPKTINFO and IPV6_PKTINFO with struct in6_pktinfo on a macOS host.
#define __APPLE_USE_RFC_3542
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/network/network-call.h"
#include <cerrno>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

// SOL_SOCKET
bool socketOption(int name, OptInfo &o) {
  switch (name) {
  case 0x0001:
    o.name = SO_DEBUG;
    return true;
  // SO_ACCEPTCONN: getsockopt fails with ENOPROTOOPT on Darwin 26 (no
  // mapping)
  case 0x0002:
    return false;
  case 0x0004:
    o.name = SO_REUSEADDR;
    return true;
  case 0x0008:
    o.name = SO_KEEPALIVE;
    return true;
  case 0x0010:
    o.name = SO_DONTROUTE;
    return true;
  case 0x0020:
    o.name = SO_BROADCAST;
    return true;
  case 0x0080:
  case 0x1080:
    o.name = SO_LINGER;
    o.kind = OptKind::LINGER;
    return true;
  case 0x0100:
    o.name = SO_OOBINLINE;
    return true;
#ifdef SO_REUSEPORT
  case 0x0200:
    o.name = SO_REUSEPORT;
    return true;
#endif
  case 0x1001:
    o.name = SO_SNDBUF;
    return true;
  case 0x1002:
    o.name = SO_RCVBUF;
    return true;
  case 0x1003:
    o.name = SO_SNDLOWAT;
    return true;
  case 0x1004:
    o.name = SO_RCVLOWAT;
    return true;
  case 0x1005:
    o.name = SO_SNDTIMEO;
    o.kind = OptKind::TIMEVAL;
    return true;
  case 0x1006:
    o.name = SO_RCVTIMEO;
    o.kind = OptKind::TIMEVAL;
    return true;
  case 0x1007:
    o.name = SO_ERROR;
    return true;
  case 0x1008:
    o.name = SO_TYPE;
    return true;
  case 0x1022:
    o.name = 0;
    o.kind = OptKind::NO_SIGPIPE;
    return true;
  }

  return false;
}

bool tcpOption(int name, OptInfo &o) {
  switch (name) {
  case 0x01:
    o.name = TCP_NODELAY;
    return true;
  case 0x02:
    o.name = TCP_MAXSEG;
    return true;
#ifdef TCP_KEEPINTVL // OpenBSD has no keepalive options of a socket
  case 0x10:
#ifdef TCP_KEEPIDLE
    o.name = TCP_KEEPIDLE;
#else
    o.name = TCP_KEEPALIVE;
#endif
    return true;
  case 0x101:
    o.name = TCP_KEEPINTVL;
    return true;
  case 0x102:
    o.name = TCP_KEEPCNT;
    return true;
#endif
  }

  return false;
}

bool ipOption(int name, OptInfo &o) {
  switch (name) {
  case 3:
    o.name = IP_TOS;
    o.kind = OptKind::INT;
    return true;
  case 4:
    o.name = IP_TTL;
    o.kind = OptKind::INT;
    return true;
  case 9:
    o.name = IP_MULTICAST_IF;
    return true;
  case 10:
    o.name = IP_MULTICAST_TTL;
    return true;
  case 11:
    o.name = IP_MULTICAST_LOOP;
    return true;
  case 12:
    o.name = IP_ADD_MEMBERSHIP;
    return true;
  case 13:
    o.name = IP_DROP_MEMBERSHIP;
    return true;
#ifdef IP_PKTINFO
  case 26:
    o.name = IP_PKTINFO;
    o.kind = OptKind::INT;
    return true;
#endif
#ifdef IP_ADD_SOURCE_MEMBERSHIP
  case 70:
    o.name = IP_ADD_SOURCE_MEMBERSHIP;
    o.kind = OptKind::SOURCE_MREQ;
    return true;
  case 71:
    o.name = IP_DROP_SOURCE_MEMBERSHIP;
    o.kind = OptKind::SOURCE_MREQ;
    return true;
  case 72:
    o.name = IP_BLOCK_SOURCE;
    o.kind = OptKind::SOURCE_MREQ;
    return true;
  case 73:
    o.name = IP_UNBLOCK_SOURCE;
    o.kind = OptKind::SOURCE_MREQ;
    return true;
#endif
  }

  return false;
}

bool ipv6Option(int name, OptInfo &o) {
  switch (name) {
  case 4:
    o.name = IPV6_UNICAST_HOPS;
    o.kind = OptKind::INT;
    return true;
  case 9:
    o.name = IPV6_MULTICAST_IF;
    return true;
  case 10:
    o.name = IPV6_MULTICAST_HOPS;
    return true;
  case 11:
    o.name = IPV6_MULTICAST_LOOP;
    return true;
  case 12:
    o.name = IPV6_JOIN_GROUP;
    return true;
  case 13:
    o.name = IPV6_LEAVE_GROUP;
    return true;
  case 27:
    o.name = IPV6_V6ONLY;
    o.kind = OptKind::INT;
    return true;
#ifdef IPV6_RECVPKTINFO
  case 61:
    o.name = IPV6_RECVPKTINFO;
    o.kind = OptKind::INT;
    return true;
#endif
  }

  return false;
}

// The options that a program of Darwin sets. False when the host has no such
// option.
bool mapOption(int level, int name, OptInfo &o) {
  o.kind = OptKind::INT;

#ifdef MCAST_JOIN_SOURCE_GROUP
  // The multicast options of RFC 3678, the same for both IP levels.
  if ((level == IPPROTO_IP || level == IPPROTO_IPV6) && name >= 80 &&
      name <= 85) {
    static const int Host[] = {
        MCAST_JOIN_GROUP,         MCAST_LEAVE_GROUP,  MCAST_JOIN_SOURCE_GROUP,
        MCAST_LEAVE_SOURCE_GROUP, MCAST_BLOCK_SOURCE, MCAST_UNBLOCK_SOURCE};
    o.level = level;
    o.name = Host[name - 80];
    o.kind = name <= 81 ? OptKind::GROUP_REQ : OptKind::GROUP_SOURCE_REQ;
    return true;
  }
#endif

  switch (level) {
  case DARWIN_SOL_SOCKET:
    o.level = SOL_SOCKET;
    return socketOption(name, o);

  case IPPROTO_TCP:
    o.level = IPPROTO_TCP;
    return tcpOption(name, o);

  case IPPROTO_IP:
    o.level = IPPROTO_IP;
    o.kind = OptKind::RAW;
    return ipOption(name, o);

  case IPPROTO_IPV6:
    o.level = IPPROTO_IPV6;
    o.kind = OptKind::RAW;
    return ipv6Option(name, o);
  }

  return false;
}

// The options of SOL_LOCAL, which has the number of IPPROTO_IP.
bool mapLocalOption(int fd, int level, int name, OptInfo &o) {
#if defined(__linux__) && defined(SO_PEERCRED)
  int domain = 0;
  socklen_t len = sizeof domain;

  if (level == 0 && name >= 1 && name <= 3 &&
      getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &len) == 0 &&
      domain == AF_UNIX) {
    o.kind = name == 1 ? OptKind::PEER_CRED : OptKind::PEER_PID;
    return true;
  }
#else
  (void)fd, (void)level, (void)name, (void)o;
#endif
  return false;
}

// An option that is not known: ENOPROTOOPT at a level that Darwin has, else
// EINVAL (no such protocol).
int64_t badOption(int level) {
  switch (level) {
  case DARWIN_SOL_SOCKET:
  case 0:  // IPPROTO_IP
  case 6:  // IPPROTO_TCP
  case 17: // IPPROTO_UDP
  case 41: // IPPROTO_IPV6
    return -darwin::NO_PROTOCOL_OPTION;
  }

  return -darwin::INVALID_ARGUMENT;
}

} // namespace

// The result of setsockopt. Darwin takes the socket options on a Unix socket,
// where they have no effect; Linux refuses SO_REUSEPORT.
int64_t NetCall::setResult(int fd, const OptInfo &o, int rc) {
  if (rc != 0 && errno == EOPNOTSUPP && o.level == SOL_SOCKET && unixSocket(fd))
    return 0;

  return rc == 0 ? 0 : fail(errno);
}

int64_t NetCall::setIntOption(int fd, const OptInfo &o, const uint8_t *in,
                              uint64_t len) {
  if (len < 1 || len > 4 || (o.level == SOL_SOCKET && len < 4))
    return -darwin::INVALID_ARGUMENT;

  int32_t v = 0;

  if (len == 4)
    v = (int32_t)get32(in);
  else
    v = in[0]; // a u_char, as IP_MULTICAST_TTL takes it

  return setResult(fd, o, setsockopt(fd, o.level, o.name, &v, sizeof v));
}

int64_t NetCall::setTimeoutOption(int fd, const OptInfo &o, const uint8_t *in,
                                  uint64_t len) {
  if (len < (uint64_t)(ws == 8 ? 16 : 8))
    return -darwin::INVALID_ARGUMENT;

  int64_t sec = 0;
  int32_t usec;
  memcpy(&sec, in, ws);

  if (ws == 4)
    sec = (int32_t)sec;

  usec = (int32_t)get32(in + (ws == 8 ? 8 : 4));

  if (sec < 0 || usec < 0 || usec >= 1000000)
    return -darwin::INVALID_ARGUMENT;

  timeval tv;
  tv.tv_sec = (time_t)sec;
  tv.tv_usec = usec;
  return setResult(fd, o, setsockopt(fd, o.level, o.name, &tv, sizeof tv));
}

#ifdef IP_ADD_SOURCE_MEMBERSHIP
int64_t NetCall::setSourceMembership(int fd, const OptInfo &o,
                                     const uint8_t *in, uint64_t len) {
  // struct ip_mreq_source: Darwin has group, source, interface; Linux group,
  // interface, source.
  if (len != 12)
    return -darwin::INVALID_ARGUMENT;

  ip_mreq_source m = {};
  memcpy(&m.imr_multiaddr, in, 4);
  memcpy(&m.imr_sourceaddr, in + 4, 4);
  memcpy(&m.imr_interface, in + 8, 4);
  return setResult(fd, o, setsockopt(fd, o.level, o.name, &m, sizeof m));
}
#endif

#ifdef MCAST_JOIN_SOURCE_GROUP
int64_t NetCall::setGroupMembership(int fd, const OptInfo &o, const uint8_t *in,
                                    uint64_t len) {
  // struct group_req and group_source_req: the interface index, then one or
  // two sockaddr_storage, without the padding of the host.
  bool source = o.kind == OptKind::GROUP_SOURCE_REQ;

  if (len != (source ? 260u : 132u))
    return -darwin::INVALID_ARGUMENT;

  group_source_req g = {};
  g.gsr_interface = get32(in);
  sockaddr_storage *to[] = {&g.gsr_group, &g.gsr_source};

  for (int i = 0; i <= (int)source; i++) {
    socklen_t hl;
    uint64_t at = a[3] + 4 + i * 128;
    uint8_t saLen = in[4 + i * 128];
    int64_t r = loadAddr(at, saLen, *to[i], hl);

    if (r < 0)
      return r;
  }

  // group_req is the start of group_source_req.
  return setResult(fd, o,
                   setsockopt(fd, o.level, o.name, &g,
                              source ? sizeof g : sizeof(group_req)));
}
#endif

int64_t NetCall::setLingerOption(int fd, const OptInfo &o, const uint8_t *in,
                                 uint64_t len) {
  if (len < 8)
    return -darwin::INVALID_ARGUMENT;

  linger l;
  l.l_onoff = (int)get32(in);
  l.l_linger = (int)get32(in + 4);
  return setResult(fd, o, setsockopt(fd, o.level, o.name, &l, sizeof l));
}

// setsockopt(fd, level, name, value, len)
int64_t NetCall::doSetOpt() {
  int fd = (int)(int32_t)a[0];
  OptInfo o;
  uint64_t len = a[4];
  uint8_t in[260]; // struct group_source_req

  if (len > sizeof in)
    return -darwin::INVALID_ARGUMENT;

  if (len && !mem.read(a[3], in, len))
    return -darwin::BAD_ADDRESS;

  if (!mapOption((int)(int32_t)a[1], (int)(int32_t)a[2], o))
    return badOption((int)(int32_t)a[1]);

  switch (o.kind) {
  case OptKind::NO_SIGPIPE: {
    if (len < 4)
      return -darwin::INVALID_ARGUMENT;

    int32_t v = (int32_t)get32(in);
    descriptors.setNoSigpipe(fd, v);
    return 0;
  }

  case OptKind::INT:
    return setIntOption(fd, o, in, len);

  case OptKind::TIMEVAL:
    return setTimeoutOption(fd, o, in, len);

  case OptKind::LINGER:
    return setLingerOption(fd, o, in, len);

#ifdef IP_ADD_SOURCE_MEMBERSHIP
  case OptKind::SOURCE_MREQ:
    return setSourceMembership(fd, o, in, len);
#endif

#ifdef MCAST_JOIN_SOURCE_GROUP
  case OptKind::GROUP_REQ:
  case OptKind::GROUP_SOURCE_REQ:
    return setGroupMembership(fd, o, in, len);
#endif

  default:
    return setResult(fd, o,
                     setsockopt(fd, o.level, o.name, in, (socklen_t)len));
  }
}

int NetCall::getIntOption(int fd, const OptInfo &o, uint8_t *out,
                          uint32_t &outLen) {
  int32_t v = 0;
  socklen_t l = sizeof v;
  const int rc = getsockopt(fd, o.level, o.name, &v, &l);

  if (rc == 0) {
    if (o.level == SOL_SOCKET && o.name == SO_ERROR)
      v = v ? hostToDarwinError(v) : 0;

    put32(out, (uint32_t)v);
    outLen = 4;
  }

  return rc;
}

int NetCall::getTimeoutOption(int fd, const OptInfo &o, uint8_t *out,
                              uint32_t &outLen) {
  timeval tv;
  socklen_t l = sizeof tv;
  const int rc = getsockopt(fd, o.level, o.name, &tv, &l);

  if (rc == 0) {
    int64_t sec = tv.tv_sec;
    memcpy(out, &sec, ws);
    put32(out + (ws == 8 ? 8 : 4), (uint32_t)tv.tv_usec);
    outLen = ws == 8 ? 16 : 8;
  }

  return rc;
}

int NetCall::getLingerOption(int fd, const OptInfo &o, uint8_t *out,
                             uint32_t &outLen) {
  linger lg;
  socklen_t l = sizeof lg;
  const int rc = getsockopt(fd, o.level, o.name, &lg, &l);

  if (rc == 0) {
    put32(out, (uint32_t)lg.l_onoff);
    put32(out + 4, (uint32_t)lg.l_linger);
    outLen = 8;
  }

  return rc;
}

#if defined(__linux__) && defined(SO_PEERCRED)
int NetCall::getPeerOption(int fd, const OptInfo &o, uint8_t *out,
                           uint32_t &outLen) {
  ucred cred;
  socklen_t l = sizeof cred;
  int rc = getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &l);

  if (rc == 0 && cred.uid == (uid_t)-1) { // no peer
    rc = -1;
    errno = ENOTCONN;
  } else if (rc == 0 && o.kind == OptKind::PEER_PID) {
    put32(out, (uint32_t)cred.pid);
    outLen = 4;
  } else if (rc == 0) {
    // struct xucred: version, uid, number of groups, 16 groups
    put32(out + 4, cred.uid);
    put32(out + 8, 1);
    put32(out + 12, cred.gid);
    outLen = 76;
  }

  return rc;
}
#endif

int NetCall::getOption(int fd, const OptInfo &o, uint8_t *out,
                       uint32_t &outLen) {
  switch (o.kind) {
  case OptKind::NO_SIGPIPE:
    put32(out, descriptors.hasNoSigpipe(fd) ? 1 : 0);
    outLen = 4;
    return 0;

  case OptKind::INT:
    return getIntOption(fd, o, out, outLen);

  case OptKind::TIMEVAL:
    return getTimeoutOption(fd, o, out, outLen);

  case OptKind::LINGER:
    return getLingerOption(fd, o, out, outLen);

#if defined(__linux__) && defined(SO_PEERCRED)
  case OptKind::PEER_CRED:
  case OptKind::PEER_PID:
    return getPeerOption(fd, o, out, outLen);
#endif

  default: {
    socklen_t l = 128;
    const int rc = getsockopt(fd, o.level, o.name, out, &l);
    outLen = l;
    return rc;
  }
  }
}

// getsockopt(fd, level, name, value, lenp)
int64_t NetCall::doGetOpt() {
  int fd = (int)(int32_t)a[0];
  OptInfo o;
  uint32_t room;

  if (!readU32(a[4], room))
    return -darwin::BAD_ADDRESS;

  if (!mapLocalOption(fd, (int)(int32_t)a[1], (int)(int32_t)a[2], o) &&
      !mapOption((int)(int32_t)a[1], (int)(int32_t)a[2], o)) {
    return badOption((int)(int32_t)a[1]);
  }

  uint8_t out[128];
  uint32_t outLen = 0;
  memset(out, 0, sizeof out);
  if (getOption(fd, o, out, outLen) != 0)
    return fail(errno);

  uint32_t n = outLen < room ? outLen : room;

  if ((n && !mem.store(a[3], out, n)) || !writeU32(a[4], n))
    return -darwin::BAD_ADDRESS;

  return 0;
}
