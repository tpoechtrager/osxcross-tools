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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_NETWORK_CALL_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_NETWORK_CALL_H

// The calls on sockets, readiness, ioctl and the resolver (Call::NET): class
// NetCall and what its files share.

#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/network/addresses.h"
#include "syscalls/network/errors.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <cstring>
#include <functional>
#include <netdb.h>
#include <string>
#include <vector>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <cstdint>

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

struct FlagBit {
  int darwin;
  int host;
};

inline int mapBits(const FlagBit *table, size_t n, int in, bool toHost) {
  int out = 0;

  for (size_t i = 0; i < n; i++) {
    int from = toHost ? table[i].darwin : table[i].host;
    int to = toHost ? table[i].host : table[i].darwin;

    if (in & from)
      out |= to;
  }

  return out;
}

inline void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

inline uint32_t get32(const uint8_t *p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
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

// The descriptors in the SCM_RIGHTS messages of 'hm'.
std::vector<int> receivedDescriptors(msghdr &hm);

// Converts the control messages of 'hm' into 'gc', at most 'controllen' bytes.
// A descriptor that does not fit is left in 'dropped' and MSG_CTRUNC is set in
// 'outFlags'.
void receivedControl(msghdr &hm, uint32_t controllen, std::vector<uint8_t> &gc,
                     std::vector<int> &kept, std::vector<int> &dropped,
                     int &outFlags);

class HostIov;
struct MsgHeader; // messages.cpp

// The descriptors of one poll: the array of the program (8 bytes each), that
// for the host, and which of them the program may not use (POLLNVAL).
struct PollSet {
  std::vector<uint8_t> raw;
  std::vector<pollfd> host;
  std::vector<int> invalid;
};

// One network call. Constructed for each call, on the thread that makes it,
// with the lock of the loader held; blockingCall and resolve() drop it while
// they wait. It keeps nothing: what lasts is in 'descriptors'.
class NetCall {
public:
  NetCall(Machine &machine, Syscalls &calls, Descriptors &descriptors,
          const uint64_t *a)
      : machine(machine), calls(calls), descriptors(descriptors), a(a),
        mem(machine.mem()), ws(machine.arch().ws) {}

  // Returns the result of the call: a value or -errno of Darwin. Sets nothing
  // itself.
  int64_t run(NetOp op);

private:
  Machine &machine;
  Syscalls &calls;
  Descriptors &descriptors;
  const uint64_t *a;
  Memory &mem;
  const int ws;

  // ---- Helpers of all calls ----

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

  bool known(int fd) const { return descriptors.mayBeUsed(fd); }

  void adopt(int fd) {
    descriptors.add(fd, false);
    descriptors.markSocket(fd);
  }

  bool readU32(uint64_t addr, uint32_t &v) { return mem.read(addr, &v, 4); }

  bool writeU32(uint64_t addr, uint32_t v) { return mem.store(addr, &v, 4); }

  // Copies the address 'sa' (a socket address of the host) into the program's
  // buffer at 'buf' whose size is in the u32 at 'lenp' (an address longer than
  // the buffer is cut, the length reported is the full one).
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

  // ---- Sockets (network-call.cpp) ----

  int64_t doSocket();
  int64_t doSocketPair();
  int64_t doBind();
  int64_t doShutdown();
  int64_t fdTableSize() const;
  int64_t doAccept();
  int64_t doConnect();
  int64_t doName(bool peer);
  int64_t doIoctl();

  // ---- Sending and receiving (messages.cpp, control-messages.cpp) ----

  template <class F>
  int64_t transfer(ssize_t &n, int guestFlags, size_t total, F call);
  int64_t doSendTo();
  int64_t doRecvFrom();
  int64_t doSendMsg();
  bool loadMsgHeader(MsgHeader &msg);
  int64_t storeReceived(msghdr &hm, MsgHeader &msg, HostIov &data, ssize_t n);
  int64_t sentControl(uint64_t control, uint32_t controllen,
                      std::vector<uint8_t> &cbuf);
  // The program gets the descriptors 'kept'; 'dropped' are closed.
  void takeDescriptors(const std::vector<int> &kept,
                       const std::vector<int> &dropped);
  int64_t doRecvMsg();

  // ---- Socket options (socket-options.cpp) ----

  int64_t doSetOpt();
  int64_t doGetOpt();

  // 'in' and 'len' are the value that the program passed.
  int64_t setResult(int fd, const OptInfo &o, int rc);
  int64_t setIntOption(int fd, const OptInfo &o, const uint8_t *in,
                       uint64_t len);
  int64_t setTimeoutOption(int fd, const OptInfo &o, const uint8_t *in,
                           uint64_t len);
  int64_t setLingerOption(int fd, const OptInfo &o, const uint8_t *in,
                          uint64_t len);
  int64_t setSourceMembership(int fd, const OptInfo &o, const uint8_t *in,
                              uint64_t len);
  int64_t setGroupMembership(int fd, const OptInfo &o, const uint8_t *in,
                             uint64_t len);
  // Writes the value of the option, at most 128 bytes, to 'out'. Returns that
  // of the host call, with errno.
  int getOption(int fd, const OptInfo &o, uint8_t *out, uint32_t &outLen);
  int getIntOption(int fd, const OptInfo &o, uint8_t *out, uint32_t &outLen);
  int getTimeoutOption(int fd, const OptInfo &o, uint8_t *out,
                       uint32_t &outLen);
  int getLingerOption(int fd, const OptInfo &o, uint8_t *out, uint32_t &outLen);
  int getPeerOption(int fd, const OptInfo &o, uint8_t *out, uint32_t &outLen);

  // ---- poll and select (poll.cpp) ----

  int64_t doPoll();
  // Reads the array of the program into 'set'. Sets 'timeout' to 0 when an
  // entry is an event already.
  int64_t loadPollSet(PollSet &set, int &timeout);
  int pollHost(std::vector<pollfd> &hp, int ms, int64_t &interrupted);
  // Writes the events back and returns how many entries have some.
  int64_t storePollResults(PollSet &set);

  // ---- Name resolution (name-lookup.cpp) ----

  void resolve(const std::function<void()> &call);
  int64_t doGetAddrInfo();
  int64_t readHints(uint64_t addr, const std::string *node, addrinfo &hints);
  int64_t doGetNameInfo();
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_NETWORK_NETWORK_CALL_H
