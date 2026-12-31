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

// Sockets, readiness, descriptor control and name resolution: Call::Net.
//
// The guest's sockets are host sockets, as its files are host files. The
// runtime passes the operation and a block of eight 64-bit words (the
// arguments, widened) that holds what the Darwin function got. This file
// converts the parts that differ between Darwin and the host: struct sockaddr
// (with sa_len, AF_INET6 is 30), msghdr and cmsghdr (SCM_RIGHTS), the numbers
// of options and flags, the errno values, struct pollfd events, addrinfo.
//
// A negative result is -errno of Darwin, or -NET_RETRY when a handler with
// SA_RESTART interrupted the call and the runtime has to call again
// (macho-runtime/include/mrunnet.h).
// IPV6_RECVPKTINFO and IPV6_PKTINFO with struct in6_pktinfo on a macOS host.
#define __APPLE_USE_RFC_3542
#include "core/machine.h"
#include "host.h"
#include "iov.h"
#include "net-interfaces.h"
#include "support/fds.h"
#include "support/own-files-thread.h"
#include "support/path.h"
#include "support/darwin-errors.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <fcntl.h>
#include <functional>
#include <algorithm>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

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

namespace {

// Keep in sync with macho-runtime/include/mrunnet.h.
enum class NetOp : uint64_t {
  SOCKET = 0,
  SOCKET_PAIR = 1,
  BIND = 2,
  LISTEN = 3,
  ACCEPT = 4,
  CONNECT = 5,
  SEND_TO = 6,
  RECV_FROM = 7,
  SEND_MSG = 8,
  RECV_MSG = 9,
  SHUTDOWN = 10,
  GET_SOCK_NAME = 11,
  GET_PEER_NAME = 12,
  SET_SOCK_OPT = 13,
  GET_SOCK_OPT = 14,
  POLL = 15,
  // 16 was fcntl, which libc/file/file-fs.c and FILE_OP handle
  IOCTL = 17,
  GET_ADDR_INFO = 18,
  GET_NAME_INFO = 19,
  FD_TABLE_SIZE = 20,
  INTERFACES = 21,
};

enum Darwin {
  DARWIN_AF_UNSPEC = 0,
  DARWIN_AF_UNIX = 1,
  DARWIN_AF_INET = 2,
  DARWIN_AF_INET6 = 30,
  DARWIN_SOL_SOCKET = 0xffff,
  DARWIN_SCM_RIGHTS = 1,
  // struct cmsghdr: u32 length, int level, int type; data and padding follow in
  // 4 byte units
  CMSG_HEADER = 12,
  MAX_SOCKADDR = 255,
  NET_RETRY = 0x4000, // not an errno: the runtime calls again
  MAX_IOV = 1024,
};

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

struct FlagBit {
  int darwin;
  int host;
};

int mapBits(const FlagBit *table, size_t n, int in, bool toHost) {
  int out = 0;

  for (size_t i = 0; i < n; i++) {
    int from = toHost ? table[i].darwin : table[i].host;
    int to = toHost ? table[i].host : table[i].darwin;

    if (in & from)
      out |= to;
  }

  return out;
}

// MSG_NOSIGNAL (0x80000 in the newer SDKs): SIGPIPE is ignored by the loader,
// so the host flag is always set.
const FlagBit MsgFlags[] = {
    {0x1, MSG_OOB},          {0x2, MSG_PEEK},      {0x4, MSG_DONTROUTE},
    {0x8, MSG_EOR},          {0x10, MSG_TRUNC},    {0x20, MSG_CTRUNC},
    {0x40, MSG_WAITALL},     {0x80, MSG_DONTWAIT},
#ifdef MSG_NOSIGNAL
    {0x80000, MSG_NOSIGNAL},
#endif
};

// A flag of the C library (libc/mach/mach-ipc.c) for calls with MSG_DONTWAIT
// that it makes with a lock held: no signal handler may run before they return.
const int GuestMsgLocked = 0x40000000;

// flags that recvmsg reports in msg_flags
const int MsgReceived = 0x1 | 0x8 | 0x10 | 0x20;

int toHostMsg(int flags) {
  int out =
      mapBits(MsgFlags, sizeof MsgFlags / sizeof MsgFlags[0], flags, true);
#ifdef MSG_NOSIGNAL
  out |= MSG_NOSIGNAL;
#endif
  return out;
}

int toDarwinMsg(int flags) {
  return mapBits(MsgFlags, sizeof MsgFlags / sizeof MsgFlags[0], flags, false) &
         MsgReceived;
}

const FlagBit PollEvents[] = {
    {0x1, POLLIN},      {0x2, POLLPRI},     {0x4, POLLOUT},
    {0x8, POLLERR},     {0x10, POLLHUP},    {0x20, POLLNVAL},
    {0x40, POLLRDNORM}, {0x80, POLLRDBAND}, {0x100, POLLWRBAND},
};

const FlagBit AiFlags[] = {
    {0x1, AI_PASSIVE},        {0x2, AI_CANONNAME},    {0x4, AI_NUMERICHOST},
    {0x1000, AI_NUMERICSERV}, {0x400, AI_ADDRCONFIG},
#ifdef AI_V4MAPPED // not on OpenBSD, neither is AI_ALL
    {0x100, AI_ALL},          {0x800, AI_V4MAPPED},   {0x200, AI_V4MAPPED},
#endif
};

const FlagBit NiFlags[] = {
    {0x1, NI_NOFQDN},      {0x2, NI_NUMERICHOST}, {0x4, NI_NAMEREQD},
    {0x8, NI_NUMERICSERV}, {0x10, NI_DGRAM},
};

// getaddrinfo and getnameinfo error codes of Darwin.
int darwinGaiError(int e) {
  switch (e) {
  case 0:
    return 0;
  case EAI_AGAIN:
    return 2;
  case EAI_BADFLAGS:
    return 3;
  case EAI_FAIL:
    return 4;
  case EAI_FAMILY:
    return 5;
  case EAI_MEMORY:
    return 6;
#ifdef EAI_NODATA
  case EAI_NODATA:
    return 7;
#endif
  case EAI_NONAME:
    return 8;
  case EAI_SERVICE:
    return 9;
  case EAI_SOCKTYPE:
    return 10;
  case EAI_SYSTEM:
    return 11;
  case EAI_OVERFLOW:
    return 14;
#ifdef EAI_ADDRFAMILY
  case EAI_ADDRFAMILY:
    // glibc's answer for a numeric address of the other family; Darwin's is
    // EAI_NONAME
    return 8;
#endif
  }

  return 4;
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

// The Darwin form of a host address. Empty when the family is not one the guest
// knows.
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

enum class OptKind {
  INT,
  TIMEVAL,
  LINGER,
  RAW,
  NO_SIGPIPE,
  SOURCE_MREQ,
  GROUP_REQ,
  GROUP_SOURCE_REQ,
  BYTES,
  PEER_CRED,
  PEER_PID
};

struct OptInfo {
  int level;
  int name;
  OptKind kind;
};

// The options that a program of Darwin sets. 0 when the host has no such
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

  case IPPROTO_TCP:
    o.level = IPPROTO_TCP;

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

  case IPPROTO_IP:
    o.level = IPPROTO_IP;
    o.kind = OptKind::RAW;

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

  case IPPROTO_IPV6:
    o.level = IPPROTO_IPV6;
    o.kind = OptKind::RAW;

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

void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

uint32_t get32(const uint8_t *p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

// The packet information of a datagram (the address and interface to send from,
// or those it arrived at). struct in_pktinfo and in6_pktinfo are the same on
// Darwin and the host; the types are not.
struct PktInfo {
  int level, type, hostType;
  size_t size;
};

const PktInfo PktInfos[] = {
#ifdef IP_PKTINFO
    {IPPROTO_IP, 26, IP_PKTINFO, 12},
#endif
#ifdef IPV6_PKTINFO
    {IPPROTO_IPV6, 46, IPV6_PKTINFO, 20},
#endif
};

struct HostCmsg {
  int level, type;
  std::vector<uint8_t> data;
};

// Everything that one call needs. Constructed for each call.
class NetCall {
public:
  NetCall(Machine &machine, Syscalls &calls, std::set<int> &files,
          std::set<int> &sockets, std::set<int> &cloexec,
          std::map<int, int> &noSigpipe, std::map<int, int> &shutSides,
          const uint64_t *a)
      : machine(machine), calls(calls), files(files), sockets(sockets),
        cloexec(cloexec), noSigpipe(noSigpipe), shutSides(shutSides), a(a),
        mem(machine.mem()), ws(machine.arch().ws) {}

  // Returns the result of the call: a value or -errno of Darwin. Sets nothing
  // itself.
  int64_t run(NetOp op);

private:
  Machine &machine;
  Syscalls &calls;
  std::set<int> &files;
  std::set<int> &sockets;
  std::set<int> &cloexec;
  std::map<int, int> &noSigpipe;
  std::map<int, int> &shutSides;
  const uint64_t *a;
  Memory &mem;
  const int ws;

  // Whether a stream socket has read the end of the stream (the peer closed or
  // shut its write side).
  static bool peerClosed(int fd) {
    int type = 0;
    socklen_t tl = sizeof type;
    char c;

    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl) != 0 ||
        type != SOCK_STREAM) {
      return false;
    }

    return recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0;
  }

  static bool hungUp(int fd) {
    pollfd p = {fd, POLLIN, 0};
    return poll(&p, 1, 0) > 0 && (p.revents & POLLHUP);
  }

  static bool unixSocket(int fd) {
    sockaddr_storage ss;
    socklen_t sl = sizeof ss;
    return getsockname(fd, (sockaddr *)&ss, &sl) == 0 &&
           ss.ss_family == AF_UNIX;
  }

  // The send failed with EPIPE. A socket that was never connected is ENOTCONN
  // on Darwin. Else SIGPIPE, unless the call has MSG_NOSIGNAL (0x80000) or the
  // socket SO_NOSIGPIPE.
  int64_t brokenPipe(int fd, int guestFlags) {
    int e = errno;

    if (neverConnected(fd))
      return -darwin::NOT_CONNECTED;

    errno = e;

    if (!(guestFlags & 0x80000))
      calls.brokenPipe(fd);

    return 0;
  }

  static int64_t fail(int hostErrno) { return -hostToDarwinError(hostErrno); }

  bool known(int fd) const { return fd >= 0 && (fd <= 2 || files.count(fd)); }

  void adopt(int fd) {
    files.insert(fd);
    sockets.insert(fd);
    cloexec.erase(fd);
  }

  bool readU32(uint64_t addr, uint32_t &v) { return mem.read(addr, &v, 4); }

  bool writeU32(uint64_t addr, uint32_t v) { return mem.store(addr, &v, 4); }

  // Copies the address ADDR (a socket address of the host) into the guest's
  // buffer at BUF whose size is in the u32 at LENP (an address longer than the
  // buffer is cut, the length reported is the full one).
  int64_t storeAddr(uint64_t buf, uint64_t lenp, const sockaddr *sa,
                    socklen_t hostLen) {
    if (!buf || !lenp)
      return 0;

    uint32_t room;

    if (!readU32(lenp, room))
      return -darwin::BAD_ADDRESS;

    std::vector<uint8_t> g = toGuestAddr(sa, hostLen);
    uint32_t n = (uint32_t)(g.size() < room ? g.size() : room);

    if ((n && !mem.store(buf, g.data(), n)) ||
        !writeU32(lenp, (uint32_t)g.size())) {
      return -darwin::BAD_ADDRESS;
    }

    return 0;
  }

  int64_t loadAddr(uint64_t addr, uint64_t len, sockaddr_storage &ss,
                   socklen_t &hostLen) {
    if (len < 2 || len > MAX_SOCKADDR)
      return -darwin::INVALID_ARGUMENT;

    uint8_t g[MAX_SOCKADDR];

    if (!mem.read(addr, g, len))
      return -darwin::BAD_ADDRESS;

    return -toHostAddr(g, len, ss, hostLen);
  }

  int64_t doSocket();
  int64_t doSocketPair();
  int64_t doBind();
  int64_t doAccept();
  int64_t doConnect();
  template <class F>
  int64_t transfer(ssize_t &n, int guestFlags, size_t total, F call);
  int64_t doSendTo();
  int64_t doRecvFrom();
  int64_t doSendMsg();
  int64_t doRecvMsg();
  int64_t doName(bool peer);
  int64_t doSetOpt();
  int64_t doGetOpt();
  int64_t doPoll();
  int64_t doIoctl();
  void resolve(const std::function<void()> &call);
  int64_t doGetAddrInfo();
  int64_t doGetNameInfo();
};

int64_t NetCall::run(NetOp op) {
  int fd = (int)(int32_t)a[0];

  switch (op) {
  case NetOp::SOCKET:
    return doSocket();
  case NetOp::SOCKET_PAIR:
    return doSocketPair();
  case NetOp::POLL:
    return doPoll();
  case NetOp::FD_TABLE_SIZE: {
    // The size of the descriptor table on Darwin: 25 entries, doubled from 50
    // whenever a descriptor does not fit.
    int top = files.empty() ? 2 : std::max(2, *files.rbegin());
    int size = 25;

    while (size <= top)
      size = size < 50 ? 50 : size * 2;

    return size;
  }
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
  case NetOp::BIND: {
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
  case NetOp::SHUTDOWN: {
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
    int have = shutSides.count(fd) ? shutSides[fd] : 0;

    if (!(have & 1) && peerClosed(fd)) {
      // A peer of AF_UNIX that closed shuts both sides; one that only shut its
      // write side does not.
      have |= unixSocket(fd) && hungUp(fd) ? 3 : 1;
    }

    if (have & need)
      return -darwin::NOT_CONNECTED;

    if (shutdown(fd, how) != 0)
      return fail(errno);

    shutSides[fd] = have | need;
    return 0;
#endif
  }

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

int64_t NetCall::doAccept() {
  int fd = (int)(int32_t)a[0];

  calls.beforeTransfer(fd, false, 0);

  sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int nfd;

  Signals::FdWait closable(calls.signals(), fd);

  if (int64_t g = machine.blockingCall(true, nfd, [&] {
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
  if (noSigpipe.count(fd))
    noSigpipe[nfd] = 1;

  return nfd;
}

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

  if (int64_t g = machine.blockingCall(false, rc, [&] {
        return connect((int)(int32_t)a[0], (sockaddr *)&ss, hl);
      })) {
    return g;
  }

  return rc == 0 ? 0 : fail(errno);
}

// The host call of the send and receive functions, see Machine::blockingCall.
// With MSG_DONTWAIT it does not wait, and no signal ends it.
template <class F>
int64_t NetCall::transfer(ssize_t &n, int guestFlags, size_t total, F call) {
  if (toHostMsg(guestFlags) & MSG_DONTWAIT) {
    machine.promptCall(
        n, [&] { return call(0); }, !(guestFlags & GuestMsgLocked));
    return 0;
  }

  Signals::FdWait closable(calls.signals(), (int)(int32_t)a[0]);
  const int64_t g = machine.blockingTransfer(n, total, call);

  if (closable.closed() && n < 0)
    errno = EBADF; // for the caller, which looks at it after this scope

  return g;
}

// Whether a receive with MSG_WAITALL waits for more after a part: only a stream
// has one.
static bool receivesAll(int fd, int hostFlags) {
  int type = 0;
  socklen_t len = sizeof type;

  return (hostFlags & MSG_WAITALL) && !(hostFlags & MSG_PEEK) &&
         getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0 &&
         type == SOCK_STREAM;
}

// sendto(fd, buf, len, flags, addr, addrlen)
int64_t NetCall::doSendTo() {
  int fd = (int)(int32_t)a[0];
  int flags = toHostMsg((int)(int32_t)a[3]);
  uint64_t len = a[2];
  sockaddr_storage ss;
  socklen_t hl = 0;

  if (len > INT_MAX) // as Darwin
    return -darwin::INVALID_ARGUMENT;

  if (a[4]) {
    int64_t r = loadAddr(a[4], a[5], ss, hl);

    if (r < 0)
      return r;
  }

  Machine::HostBuffer data(mem, a[1], len, false);

  if (len && !data.valid())
    return -darwin::BAD_ADDRESS;

  if (a[4]) { // a datagram socket with a peer does not take another address
    int type = 0;
    socklen_t tl = sizeof type;
    sockaddr_storage ps;
    socklen_t pl = sizeof ps;

    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl) == 0 &&
        type == SOCK_DGRAM && getpeername(fd, (sockaddr *)&ps, &pl) == 0) {
      return -darwin::ALREADY_CONNECTED;
    }
  }

  if (!(flags & MSG_DONTWAIT))
    calls.beforeTransfer(fd, true, len);

  ssize_t n;
  const bool noWait = sendsNoWait(fd);
  flags |= noWait ? MSG_DONTWAIT : 0;

  if (int64_t g = transfer(n, (int)(int32_t)a[3], len, [&](size_t done) {
        return sendto(fd, data.data() + done, len - done, flags,
                      a[4] ? (sockaddr *)&ss : nullptr, hl);
      })) {
    return g;
  }

  if (n < 0 && noWait && errno == EAGAIN)
    errno = ENOBUFS;

  if (n < 0 && sendReset(fd))
    errno = EPIPE;

  if (n < 0 && errno == EPIPE) {
    int64_t r = brokenPipe(fd, (int)(int32_t)a[3]);

    if (r)
      return r;
  }

  return n < 0 ? fail(errno) : n;
}

// recvfrom(fd, buf, len, flags, addr, addrlenp)
int64_t NetCall::doRecvFrom() {
  int fd = (int)(int32_t)a[0];
  int flags = toHostMsg((int)(int32_t)a[3]);
  uint64_t len = a[2];

  if (len > INT_MAX)
    return -darwin::INVALID_ARGUMENT;

  if (!(flags & MSG_DONTWAIT))
    calls.beforeTransfer(fd, false, len, receivesAll(fd, flags));

  Machine::HostBuffer data(mem, a[1], len, true);
  sockaddr_storage ss;
  socklen_t hl = sizeof ss;
  ssize_t n;

  if (int64_t g = transfer(n, (int)(int32_t)a[3],
                           receivesAll(fd, flags) ? len : 0, [&](size_t done) {
                             return recvfrom(fd, data.data() + done, len - done,
                                             flags, (sockaddr *)&ss, &hl);
                           })) {
    return g;
  }

  if (n < 0 && unixStreamReset(fd)) {
    n = 0;
    hl = 0;
  }

  if (n < 0)
    return fail(errno);

  if (n && !data.filled(std::min<uint64_t>(n, len)))
    return -darwin::BAD_ADDRESS;

  int64_t r = hl ? storeAddr(a[4], a[5], (sockaddr *)&ss, hl) : 0;

  if (!hl && a[4] && a[5])
    writeU32(a[5], 0);

  return r < 0 ? r : n;
}

// struct msghdr of Darwin: name, namelen, iov, iovlen, control, controllen,
// flags. The pointers have the size of the guest's, so the offsets depend on
// it.
struct MsgLayout {
  int name, namelen, iov, iovlen, control, controllen, flags;
};

const MsgLayout MSG64 = {0, 8, 16, 24, 32, 40, 44};
const MsgLayout MSG32 = {0, 4, 8, 12, 16, 20, 24};

int64_t NetCall::doSendMsg() {
  int fd = (int)(int32_t)a[0];
  const MsgLayout &offsets = ws == 8 ? MSG64 : MSG32;
  uint8_t h[48];

  if (!mem.read(a[1], h, ws == 8 ? 48 : 28))
    return -darwin::BAD_ADDRESS;

  uint64_t name = 0, control = 0, iov = 0;
  uint32_t namelen, iovlen, controllen;
  memcpy(&name, h + offsets.name, ws);
  memcpy(&iov, h + offsets.iov, ws);
  memcpy(&control, h + offsets.control, ws);
  namelen = get32(h + offsets.namelen);
  iovlen = get32(h + offsets.iovlen);
  controllen = get32(h + offsets.controllen);

  if (iovlen > MAX_IOV)
    return -darwin::MESSAGE_TOO_LONG;

  HostIov data;

  if (!data.load(machine, iov, iovlen, false))
    return data.fault ? -darwin::BAD_ADDRESS : -darwin::INVALID_ARGUMENT;

  sockaddr_storage ss;
  socklen_t hl = 0;

  if (name && namelen) {
    int64_t r = loadAddr(name, namelen, ss, hl);

    if (r < 0)
      return r;
  }

  // The control messages: SCM_RIGHTS and the packet information.
  std::vector<uint8_t> cbuf;

  if (control && controllen) {
    std::vector<uint8_t> g(controllen > 65536 ? 65536 : controllen);

    if (!mem.read(control, g.data(), g.size()))
      return -darwin::BAD_ADDRESS;

    size_t off = 0;
    std::vector<HostCmsg> messages;

    while (off + CMSG_HEADER <= g.size()) {
      uint32_t clen = get32(&g[off]);
      int level = (int)get32(&g[off + 4]);
      int type = (int)get32(&g[off + 8]);

      if (clen < CMSG_HEADER || off + clen > g.size())
        return -darwin::INVALID_ARGUMENT;

      HostCmsg m;

      if (level == DARWIN_SOL_SOCKET && type == DARWIN_SCM_RIGHTS) {
        for (size_t i = off + CMSG_HEADER; i + 4 <= off + clen; i += 4) {
          int f = (int)get32(&g[i]);

          if (!known(f))
            return -darwin::BAD_DESCRIPTOR;

          m.data.insert(m.data.end(), (uint8_t *)&f, (uint8_t *)&f + sizeof f);
        }

        m.level = SOL_SOCKET;
        m.type = SCM_RIGHTS;
      } else {
        const PktInfo *p = nullptr;

        for (const PktInfo &k : PktInfos)
          if (k.level == level && k.type == type &&
              clen == CMSG_HEADER + k.size)
            p = &k;

        if (!p)
          return -darwin::INVALID_ARGUMENT;

        m.level = p->level;
        m.type = p->hostType;
        m.data.assign(&g[off + CMSG_HEADER], &g[off + CMSG_HEADER] + p->size);
      }

      messages.push_back(m);
      off += (clen + 3) & ~3u;
    }

    size_t space = 0;

    for (auto &m : messages)
      space += CMSG_SPACE(m.data.size());

    cbuf.assign(space, 0);
    size_t pos = 0;

    for (auto &m : messages) {
      cmsghdr *c = (cmsghdr *)&cbuf[pos];
      c->cmsg_len = CMSG_LEN(m.data.size());
      c->cmsg_level = m.level;
      c->cmsg_type = m.type;

      if (!m.data.empty())
        memcpy(CMSG_DATA(c), m.data.data(), m.data.size());

      pos += CMSG_SPACE(m.data.size());
    }
  }

  int flags = toHostMsg((int)(int32_t)a[2]);

  if (!(flags & MSG_DONTWAIT))
    calls.beforeTransfer(fd, true, data.total());

  const bool noWait = sendsNoWait(fd);
  flags |= noWait ? MSG_DONTWAIT : 0;

  std::vector<iovec> rest;
  msghdr hm;
  memset(&hm, 0, sizeof hm);
  hm.msg_name = hl ? (void *)&ss : nullptr;
  hm.msg_namelen = hl;
  hm.msg_iov = data.data();
  hm.msg_iovlen = data.count();
  hm.msg_control = cbuf.empty() ? nullptr : cbuf.data();
  hm.msg_controllen = cbuf.size();
  ssize_t n;

  if (int64_t g =
          transfer(n, (int)(int32_t)a[2], data.total(), [&](size_t done) {
            if (done) { // the control messages went with the first part
              rest = data.rest(done);
              hm.msg_iov = rest.data();
              hm.msg_iovlen = rest.size();
              hm.msg_control = nullptr;
              hm.msg_controllen = 0;
            }

            return sendmsg(fd, &hm, flags);
          })) {
    return g;
  }

  if (n < 0 && noWait && errno == EAGAIN)
    errno = ENOBUFS;

  if (n < 0 && sendReset(fd))
    errno = EPIPE;

  if (n < 0 && errno == EPIPE) {
    int64_t r = brokenPipe(fd, (int)(int32_t)a[2]);

    if (r)
      return r;
  }

  return n < 0 ? fail(errno) : n;
}

int64_t NetCall::doRecvMsg() {
  int fd = (int)(int32_t)a[0];
  const MsgLayout &offsets = ws == 8 ? MSG64 : MSG32;
  uint8_t h[48];

  if (!mem.read(a[1], h, ws == 8 ? 48 : 28))
    return -darwin::BAD_ADDRESS;

  uint64_t name = 0, control = 0, iov = 0;
  memcpy(&name, h + offsets.name, ws);
  memcpy(&iov, h + offsets.iov, ws);
  memcpy(&control, h + offsets.control, ws);
  uint32_t namelen = get32(h + offsets.namelen);
  uint32_t iovlen = get32(h + offsets.iovlen);
  uint32_t controllen = get32(h + offsets.controllen);

  if (iovlen > MAX_IOV)
    return -darwin::MESSAGE_TOO_LONG;

  int flags = toHostMsg((int)(int32_t)a[2]);

  if (!(flags & MSG_DONTWAIT))
    calls.beforeTransfer(fd, false, 0, receivesAll(fd, flags));

  HostIov data;

  if (!data.load(machine, iov, iovlen, true))
    return data.fault ? -darwin::BAD_ADDRESS : -darwin::INVALID_ARGUMENT;

  const size_t total = data.total();
  std::vector<iovec> rest;
  sockaddr_storage ss;
  std::vector<uint8_t> cbuf(
      control && controllen ? (controllen > 32768 ? 65536 : controllen * 2 + 64)
                            : 0);
  msghdr hm;
  memset(&hm, 0, sizeof hm);
  hm.msg_name = name ? (void *)&ss : nullptr;
  hm.msg_namelen = name ? sizeof ss : 0;
  hm.msg_iov = data.data();
  hm.msg_iovlen = data.count();
  hm.msg_control = cbuf.empty() ? nullptr : cbuf.data();
  hm.msg_controllen = cbuf.size();
#ifdef MSG_CMSG_CLOEXEC
  flags |= MSG_CMSG_CLOEXEC;
#endif
  ssize_t n;

  // A second receive would lose control messages that the program asks for.
  if (int64_t g = transfer(n, (int)(int32_t)a[2],
                           cbuf.empty() && receivesAll(fd, flags) ? total : 0,
                           [&](size_t done) {
                             if (done) {
                               rest = data.rest(done);
                               hm.msg_iov = rest.data();
                               hm.msg_iovlen = rest.size();
                             }

                             return recvmsg(fd, &hm, flags);
                           })) {
    return g;
  }

  if (n < 0 && unixStreamReset(fd)) {
    n = 0;
    hm.msg_namelen = 0;
    hm.msg_controllen = 0;
    hm.msg_flags = 0;
  }

  if (n < 0)
    return fail(errno);

  std::vector<int> received; // the descriptors in the message

  for (cmsghdr *c = hm.msg_controllen ? CMSG_FIRSTHDR(&hm) : nullptr; c;
       c = CMSG_NXTHDR(&hm, c)) {
    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
      const size_t at = received.size(), size = c->cmsg_len - CMSG_LEN(0);
      received.resize(at + size / sizeof(int));
      memcpy(received.data() + at, CMSG_DATA(c), size);
    }
  }

  auto fault = [&]() -> int64_t {
    for (int nf : received)
      close(nf);

    return -darwin::BAD_ADDRESS;
  };

  if (!data.filled(std::min<size_t>(n, total)))
    return fault();

  uint32_t outNameLen = 0;
  int outFlags = toDarwinMsg(hm.msg_flags);

  if (name && hm.msg_namelen) {
    std::vector<uint8_t> g = toGuestAddr((sockaddr *)&ss, hm.msg_namelen);
    uint32_t k = (uint32_t)(g.size() < namelen ? g.size() : namelen);

    if (k && !mem.store(name, g.data(), k))
      return fault();

    outNameLen = (uint32_t)g.size();
  }

  // Convert the control messages. A descriptor that does not fit is closed
  // again and MSG_CTRUNC is set.
  std::vector<uint8_t> gc;
  std::vector<int> kept, dropped;

  for (cmsghdr *c = hm.msg_controllen ? CMSG_FIRSTHDR(&hm) : nullptr; c;
       c = CMSG_NXTHDR(&hm, c)) {
    const PktInfo *info = nullptr;

    for (const PktInfo &k : PktInfos)
      if (c->cmsg_level == k.level && c->cmsg_type == k.hostType)
        info = &k;

    if (info) {
      size_t at = gc.size();

      if (controllen < at + CMSG_HEADER + info->size) {
        outFlags |= 0x20;
        continue;
      }

      gc.resize(at + CMSG_HEADER + info->size, 0);
      put32(&gc[at], (uint32_t)(CMSG_HEADER + info->size));
      put32(&gc[at + 4], (uint32_t)info->level);
      put32(&gc[at + 8], (uint32_t)info->type);
      memcpy(&gc[at + CMSG_HEADER], CMSG_DATA(c), info->size);
      continue;
    }

    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) {
      outFlags |= 0x20;
      continue;
    }

    size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
    const uint8_t *d = CMSG_DATA(c);
    size_t room = controllen > gc.size() + CMSG_HEADER
                      ? (controllen - gc.size() - CMSG_HEADER) / 4
                      : 0;
    size_t keep = count < room ? count : room;

    for (size_t i = 0; i < count; i++) {
      int nf;
      memcpy(&nf, d + i * sizeof(int), sizeof nf);

      (i < keep ? kept : dropped).push_back(nf);
    }

    if (keep < count)
      outFlags |= 0x20;

    if (keep == 0)
      continue;

    size_t at2 = gc.size();
    gc.resize(at2 + ((CMSG_HEADER + keep * 4 + 3) & ~3u), 0);
    put32(&gc[at2], (uint32_t)(CMSG_HEADER + keep * 4));
    put32(&gc[at2 + 4], DARWIN_SOL_SOCKET);
    put32(&gc[at2 + 8], DARWIN_SCM_RIGHTS);

    for (size_t i = 0; i < keep; i++)
      memcpy(&gc[at2 + CMSG_HEADER + i * 4], d + i * sizeof(int), 4);
  }

  if (!gc.empty() && !mem.store(control, gc.data(), gc.size()))
    return fault();

  // Write back msg_namelen, msg_controllen and msg_flags.
  put32(h + offsets.namelen, outNameLen);
  put32(h + offsets.controllen, (uint32_t)gc.size());
  put32(h + offsets.flags, (uint32_t)outFlags);

  if (!mem.store(a[1] + offsets.namelen, h + offsets.namelen, 4) ||
      !mem.store(a[1] + offsets.controllen, h + offsets.controllen, 4) ||
      !mem.store(a[1] + offsets.flags, h + offsets.flags, 4)) {
    return fault();
  }

  for (int nf : dropped)
    close(nf);

  for (int nf : kept) {
    files.insert(nf);
    cloexec.erase(nf);
    struct stat st;

    if (fstat(nf, &st) == 0 && S_ISSOCK(st.st_mode))
      sockets.insert(nf);
  }

  return n;
}

// An option that is not known: ENOPROTOOPT at a level that Darwin has, else
// EINVAL (no such protocol).
static int64_t badOption(int level) {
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

int64_t NetCall::doName(bool peer) {
  sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int rc = peer ? getpeername((int)(int32_t)a[0], (sockaddr *)&ss, &len)
                : getsockname((int)(int32_t)a[0], (sockaddr *)&ss, &len);

  if (rc < 0)
    return fail(errno);

  return storeAddr(a[1], a[2], (sockaddr *)&ss, len);
}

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

  int rc;

  switch (o.kind) {
  case OptKind::NO_SIGPIPE: {
    if (len < 4)
      return -darwin::INVALID_ARGUMENT;

    int32_t v = (int32_t)get32(in);

    if (v)
      noSigpipe[fd] = 1;
    else
      noSigpipe.erase(fd);

    return 0;
  }

  case OptKind::INT: {
    if (len < 1 || len > 4 || (o.level == SOL_SOCKET && len < 4))
      return -darwin::INVALID_ARGUMENT;

    int32_t v = 0;

    if (len == 4)
      v = (int32_t)get32(in);
    else
      v = in[0]; // a u_char, as IP_MULTICAST_TTL takes it

    rc = setsockopt(fd, o.level, o.name, &v, sizeof v);
    break;
  }

  case OptKind::TIMEVAL: {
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
    rc = setsockopt(fd, o.level, o.name, &tv, sizeof tv);
    break;
  }

  case OptKind::LINGER: {
    if (len < 8)
      return -darwin::INVALID_ARGUMENT;

    linger l;
    l.l_onoff = (int)get32(in);
    l.l_linger = (int)get32(in + 4);
    rc = setsockopt(fd, o.level, o.name, &l, sizeof l);
    break;
  }

#ifdef IP_ADD_SOURCE_MEMBERSHIP
  case OptKind::SOURCE_MREQ: {
    // struct ip_mreq_source: Darwin has group, source, interface; Linux group,
    // interface, source.
    if (len != 12)
      return -darwin::INVALID_ARGUMENT;

    ip_mreq_source m = {};
    memcpy(&m.imr_multiaddr, in, 4);
    memcpy(&m.imr_sourceaddr, in + 4, 4);
    memcpy(&m.imr_interface, in + 8, 4);
    rc = setsockopt(fd, o.level, o.name, &m, sizeof m);
    break;
  }
#endif

#ifdef MCAST_JOIN_SOURCE_GROUP
  case OptKind::GROUP_REQ:
  case OptKind::GROUP_SOURCE_REQ: {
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
    rc = setsockopt(fd, o.level, o.name, &g,
                    source ? sizeof g : sizeof(group_req));
    break;
  }
#endif

  default:
    rc = setsockopt(fd, o.level, o.name, in, (socklen_t)len);
    break;
  }

  // Darwin takes the socket options on a Unix socket, where they have no
  // effect; Linux refuses SO_REUSEPORT.
  if (rc != 0 && errno == EOPNOTSUPP && o.level == SOL_SOCKET && unixSocket(fd))
    return 0;

  return rc == 0 ? 0 : fail(errno);
}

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
  int rc;

  switch (o.kind) {
  case OptKind::NO_SIGPIPE:
    put32(out, noSigpipe.count(fd) ? 1 : 0);
    outLen = 4;
    rc = 0;
    break;

  case OptKind::INT: {
    int32_t v = 0;
    socklen_t l = sizeof v;
    rc = getsockopt(fd, o.level, o.name, &v, &l);

    if (rc == 0) {
      if (o.level == SOL_SOCKET && o.name == SO_ERROR)
        v = v ? hostToDarwinError(v) : 0;

      put32(out, (uint32_t)v);
      outLen = 4;
    }

    break;
  }

  case OptKind::TIMEVAL: {
    timeval tv;
    socklen_t l = sizeof tv;
    rc = getsockopt(fd, o.level, o.name, &tv, &l);

    if (rc == 0) {
      int64_t sec = tv.tv_sec;
      memcpy(out, &sec, ws);
      put32(out + (ws == 8 ? 8 : 4), (uint32_t)tv.tv_usec);
      outLen = ws == 8 ? 16 : 8;
    }

    break;
  }

  case OptKind::LINGER: {
    linger lg;
    socklen_t l = sizeof lg;
    rc = getsockopt(fd, o.level, o.name, &lg, &l);

    if (rc == 0) {
      put32(out, (uint32_t)lg.l_onoff);
      put32(out + 4, (uint32_t)lg.l_linger);
      outLen = 8;
    }

    break;
  }

#if defined(__linux__) && defined(SO_PEERCRED)
  case OptKind::PEER_CRED:
  case OptKind::PEER_PID: {
    ucred cred;
    socklen_t l = sizeof cred;
    rc = getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &l);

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

    break;
  }
#endif

  default: {
    socklen_t l = sizeof out;
    rc = getsockopt(fd, o.level, o.name, out, &l);
    outLen = l;
    break;
  }
  }

  if (rc != 0)
    return fail(errno);

  uint32_t n = outLen < room ? outLen : room;

  if ((n && !mem.store(a[3], out, n)) || !writeU32(a[4], n))
    return -darwin::BAD_ADDRESS;

  return 0;
}

// poll(fds, nfds, timeout in ms). Returns the number of descriptors with
// events, or 0 when the timeout ended.
int64_t NetCall::doPoll() {
  uint64_t nfds = a[1];
  int timeout = (int)(int32_t)a[2];

  // The limit of the program, as in the host's poll. It also bounds the size of
  // the lists below.
  rlimit rl;

  if (getrlimit(RLIMIT_NOFILE, &rl) != 0 || nfds > rl.rlim_cur)
    return -darwin::INVALID_ARGUMENT;

  std::vector<uint8_t> raw(nfds * 8);

  if (nfds && !mem.read(a[0], raw.data(), raw.size()))
    return -darwin::BAD_ADDRESS;

  std::vector<pollfd> hp(nfds);
  std::vector<int> invalid(nfds, 0);

  for (uint64_t i = 0; i < nfds; i++) {
    int32_t fd = (int32_t)get32(&raw[i * 8]);
    uint16_t ev;
    memcpy(&ev, &raw[i * 8 + 4], 2);

    if (fd >= 0 && !known(fd)) {
      invalid[i] = 1;
      fd = -1;
      timeout = 0; // POLLNVAL is an event: nothing to wait for
    }

    hp[i].fd = fd;
    hp[i].events = (short)mapBits(
        PollEvents, sizeof PollEvents / sizeof PollEvents[0], ev, true);
    hp[i].revents = 0;
  }

  // pselect passes its signal mask (a[3], the set in a[4]). It stays for the
  // handler when a signal ends the wait.
  struct WaitMask {
    Syscalls *calls;

    ~WaitMask() {
      if (calls)
        calls->waitMaskEnd();
    }
  } waitMask = {nullptr};

  // a[5]: select, which ends when one of its descriptors is closed.
  std::vector<int> selected;

  for (size_t i = 0; a[5] && i < hp.size(); i++)
    selected.push_back(hp[i].fd);

  Signals::FdWait closable(calls.signals(), selected.data(), selected.size());

  // Darwin's pselect returns ready descriptors and leaves the signal that its
  // mask would let in pending.
  if (a[3] && poll(hp.data(), (nfds_t)nfds, 0) > 0) {
    timeout = 0;
  } else if (a[3]) {
    calls.waitMaskBegin((uint32_t)a[4]);
    waitMask.calls = &calls;
  }

  // A signal ends the wait with EINTR, also with SA_RESTART. After an
  // interruption that is not for this thread, the wait goes on for the time
  // that is left.
  int64_t interrupted = 0;
  auto doHost = [&](int ms) {
    timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int n = 0;
    interrupted = machine.blockingCall(false, n, [&] {
      for (;;) {
        int left = ms;

        if (ms > 0) {
          timespec t;
          clock_gettime(CLOCK_MONOTONIC, &t);
          int64_t used = (t.tv_sec - t0.tv_sec) * 1000 +
                         (t.tv_nsec - t0.tv_nsec) / 1000000;
          left = used >= ms ? 0 : (int)(ms - used);
        }

        int r = poll(hp.data(), (nfds_t)nfds, left);
        bool closed = false;

        // A descriptor that another thread closed during the wait: Linux
        // reports it when it looks again, Darwin waits on.
        for (size_t i = 0; r > 0 && i < hp.size(); i++) {
          if (hp[i].fd >= 0 && (hp[i].revents & POLLNVAL)) {
            hp[i].fd = -1;
            hp[i].revents = 0;
            closed = true;
            r--;
          }
        }

        if (r != 0 || !closed)
          return r;
      }
    });
    return n;
  };

  // Green threads: look first without waiting.
  if (calls.cooperative()) {
    calls.willNotBlock = true;

    if (doHost(0) == 0 && !interrupted && timeout != 0)
      calls.defer();

    timeout = 0;
  }

  int n = doHost(timeout);

  if (interrupted) {
    waitMask.calls = nullptr;
    return interrupted;
  }

  if (n < 0)
    return fail(errno);

  int count = 0;

  for (uint64_t i = 0; i < nfds; i++) {
    int ev = (int)mapBits(PollEvents, sizeof PollEvents / sizeof PollEvents[0],
                          (unsigned short)hp[i].revents, false);

    if (invalid[i])
      ev = 0x20;

    // Darwin reports the end of a pipe or terminal as readable too.
    if (ev & 0x10) {
      uint16_t requested;
      memcpy(&requested, &raw[i * 8 + 4], 2);
      ev |= requested & (0x1 | 0x40);
    }

    uint16_t rev = (uint16_t)ev;
    memcpy(&raw[i * 8 + 6], &rev, 2);

    if (ev)
      count++;
  }

  if (nfds && !mem.store(a[0], raw.data(), raw.size()))
    return -darwin::BAD_ADDRESS;

  return count;
}

// fcntl(fd, cmd, arg) for the commands that concern the host descriptor:
// F_DUPFD 0, F_DUPFD_CLOEXEC 67, F_GETFL 3, F_SETFL 4.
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

// Runs a call of the resolver of the host, which opens sockets and files,
// without the loader lock.
void NetCall::resolve(const std::function<void()> &call) {
  calls.beforeWait(); // the answer of a name server can take long

  if (!machine.cpu().threadsRun() && !HostCalls::onWorker()) {
#ifdef __APPLE__
    // The library keeps its connection to mDNSResponder. On a low number, the
    // program could replace it with dup2, and the library would then take that
    // file for its connection, wait a minute for an answer and close it.
    LowFdsTaken high;
#endif
    call();
    return;
  }

  Machine::HostWait unlocked(machine);
  runWithOwnFiles(call);
}

// getaddrinfo(node, service, hints, out, outsize). HINTS is null or four ints:
// flags, family, socktype, protocol. The result is a list in the guest's
// buffer, in this layout (little endian, as the loader writes it):
//   u32 count, then per entry: u32 family, socktype, protocol, addrlen,
//   namelen; the address (Darwin layout) and the canonical name (with its NUL),
//   each padded to 4 bytes.
// Returns 0 or the EAI code of Darwin.
int64_t NetCall::doGetAddrInfo() {
  std::string node, service;
  bool hasNode = a[0] != 0, hasService = a[1] != 0;

  if (hasNode)
    node = mem.cstring(a[0]);

  if (hasService)
    service = mem.cstring(a[1]);

  addrinfo hints;
  addrinfo *hp = nullptr;

  if (a[2]) {
    uint32_t h[4];

    if (!mem.read(a[2], h, 16))
      return -darwin::BAD_ADDRESS;

    memset(&hints, 0, sizeof hints);

    if (h[0] & ~0x1f07u)
      return 3; // EAI_BADFLAGS

    hints.ai_flags =
        mapBits(AiFlags, sizeof AiFlags / sizeof AiFlags[0], (int)h[0], true);
    int fam = hostFamily((int)h[1]);

    if (fam < 0)
      return 5; // EAI_FAMILY

    if (h[2] > 3)
      return 12; // EAI_BADHINTS: Darwin knows stream, datagram and raw

    hints.ai_family = fam;
    hints.ai_socktype = (int)h[2];
    hints.ai_protocol = (int)h[3];
    hp = &hints;

#ifdef AI_V4MAPPED
    in_addr v4;
    // Darwin gives a numeric IPv4 address as a mapped one when AF_INET6 is
    // asked for, without AI_ADDRCONFIG.
    if (hasNode && fam == AF_INET6 && !(hints.ai_flags & AI_ADDRCONFIG) &&
        inet_pton(AF_INET, node.c_str(), &v4) == 1) {
      hints.ai_flags |= AI_V4MAPPED;
    }
#endif

    // AI_ADDRCONFIG does not apply to a numeric address on macOS. glibc fails
    // for it on a host that has only the loopback interface.
    in_addr numeric4;
    in6_addr numeric6;
    bool mapped = false;
#ifdef AI_V4MAPPED
    mapped = hints.ai_flags & AI_V4MAPPED;
#endif
    if (hasNode && ((inet_pton(AF_INET, node.c_str(), &numeric4) == 1 &&
                     (fam != AF_INET6 || mapped)) ||
                    (inet_pton(AF_INET6, node.c_str(), &numeric6) == 1 &&
                     fam != AF_INET))) {
      hints.ai_flags &= ~AI_ADDRCONFIG;
    }
  }

  addrinfo *res = nullptr;
  int rc;

  resolve([&] {
    rc = getaddrinfo(hasNode ? node.c_str() : nullptr,
                     hasService ? service.c_str() : nullptr, hp, &res);
  });

  if (rc != 0)
    return darwinGaiError(rc);

  std::vector<uint8_t> out(4, 0);
  uint32_t count = 0;
  uint64_t room = a[4];

  for (addrinfo *r = res; r; r = r->ai_next) {
    std::vector<uint8_t> addr = toGuestAddr(r->ai_addr, r->ai_addrlen);
    int fam = darwinFamily(r->ai_family);

    if (addr.empty() || fam < 0)
      continue;

    std::string canon = r->ai_canonname ? r->ai_canonname : "";
    uint32_t nameLen = r->ai_canonname ? (uint32_t)canon.size() + 1 : 0;
    size_t add = 20 + ((addr.size() + 3) & ~3u) + ((nameLen + 3) & ~3u);

    if (out.size() + add > room)
      break;

    size_t at = out.size();
    out.resize(at + add, 0);
    put32(&out[at], (uint32_t)fam);
    put32(&out[at + 4], (uint32_t)r->ai_socktype);
    put32(&out[at + 8], (uint32_t)r->ai_protocol);
    put32(&out[at + 12], (uint32_t)addr.size());
    put32(&out[at + 16], nameLen);
    memcpy(&out[at + 20], addr.data(), addr.size());

    if (nameLen)
      memcpy(&out[at + 20 + ((addr.size() + 3) & ~3u)], canon.c_str(), nameLen);

    count++;
  }

  freeaddrinfo(res);

  if (count == 0)
    return 8; // EAI_NONAME: nothing the guest can use

  put32(out.data(), count);
  return mem.store(a[3], out.data(), out.size()) ? 0 : -darwin::BAD_ADDRESS;
}

// getnameinfo(addr, addrlen, host, hostlen, serv, servlen, flags)
int64_t NetCall::doGetNameInfo() {
  sockaddr_storage ss;
  socklen_t hl;
  int64_t r = loadAddr(a[0], a[1], ss, hl);

  if (r < 0)
    return r == -darwin::ADDRESS_FAMILY_NOT_SUPPORTED ? 5 : 3;

  uint32_t hostLen = (uint32_t)a[3] > 1025 ? 1025 : (uint32_t)a[3];
  uint32_t servLen = (uint32_t)a[5] > 64 ? 64 : (uint32_t)a[5];
  int flags = (int)(int32_t)a[6];

  if (flags & ~0x13f)
    return 3;

  char host[1025], serv[64];
  int rc;
  auto call = [&] {
    rc = getnameinfo(
        (sockaddr *)&ss, hl, a[2] ? host : nullptr, a[2] ? hostLen : 0,
        a[4] ? serv : nullptr, a[4] ? servLen : 0,
        mapBits(NiFlags, sizeof NiFlags / sizeof NiFlags[0], flags, true));
  };

  // An IPv4 address and a port as numbers need no file.
  if (ss.ss_family == AF_INET && (!a[2] || (flags & 0x2)) &&
      (!a[4] || (flags & 0x8))) {
    call();
  } else {
    resolve(call);
  }

  if (rc != 0)
    return darwinGaiError(rc);

  if (a[2] && !mem.store(a[2], host, strlen(host) + 1))
    return -darwin::BAD_ADDRESS;

  if (a[4] && !mem.store(a[4], serv, strlen(serv) + 1))
    return -darwin::BAD_ADDRESS;

  return 0;
}

} // namespace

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

void Syscalls::beforeTransfer(int fd, bool forWrite, size_t n, bool all) {
  if (!cooperative())
    return;

  const int flags = fcntl(fd, F_GETFL);
  struct stat st;
  pollfd p;
  p.fd = fd;
  p.events = forWrite ? POLLOUT : POLLIN;
  p.revents = 0;

  // A descriptor that is ready for writing has room for PIPE_BUF bytes, but the
  // rest of a longer write can wait.
  willNotBlock = (flags >= 0 && (flags & O_NONBLOCK)) ||
                 (!all && n <= PIPE_BUF && poll(&p, 1, 0) != 0) ||
                 (fstat(fd, &st) == 0 && S_ISREG(st.st_mode));
  beforeWait();
}

void Syscalls::waitMaskBegin(uint32_t mask) {
  machine.sigs.waitMaskBegin(mask);
}

void Syscalls::waitMaskEnd() { machine.sigs.waitMaskEnd(); }

bool Syscalls::cooperative() const {
  return !machine.cpu().realThreads() && machine.sched.multi() &&
         !HostCalls::onWorker();
}

void Syscalls::sysNet(uint64_t op, uint64_t block) {
  uint64_t a[8];

  if (!machine.mem().read(block, a, sizeof a)) {
    machine.setRet(-darwin::BAD_ADDRESS);
    return;
  }

  NetCall call(machine, *this, files, sockets, cloexec, noSigpipe, shutSides,
               a);
  const NetOp kind = static_cast<NetOp>(op);
  const int64_t r = call.run(kind);

  if (r > 0 && (kind == NetOp::SEND_TO || kind == NetOp::SEND_MSG))
    kqueues.wrote((int)(int32_t)a[0]);

  machine.setRet(r);
}
