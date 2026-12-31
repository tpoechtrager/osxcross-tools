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

// The calls that send and receive.
// IPV6_RECVPKTINFO and IPV6_PKTINFO with struct in6_pktinfo on a macOS host.
#define __APPLE_USE_RFC_3542
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "syscalls/blocking.h"
#include "syscalls/iov.h"
#include "syscalls/network/network-call.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <vector>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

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

} // namespace

// The host call of the send and receive functions, see blockingCall.
// With MSG_DONTWAIT it does not wait, and no signal ends it.
template <class F>
int64_t NetCall::transfer(ssize_t &n, int guestFlags, size_t total, F call) {
  if (toHostMsg(guestFlags) & MSG_DONTWAIT) {
    promptCall(
        machine, n, [&] { return call(0); }, !(guestFlags & GuestMsgLocked));
    return 0;
  }

  Signals::FdWait closable(calls.signals(), (int)(int32_t)a[0]);
  const int64_t g = blockingTransfer(machine, n, total, call);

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

  HostBuffer data(mem, a[1], len, false);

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

  HostBuffer data(mem, a[1], len, true);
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

const MsgLayout Msg64 = {0, 8, 16, 24, 32, 40, 44};
const MsgLayout Msg32 = {0, 4, 8, 12, 16, 20, 24};

int64_t NetCall::doSendMsg() {
  int fd = (int)(int32_t)a[0];
  const MsgLayout &offsets = ws == 8 ? Msg64 : Msg32;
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
  const MsgLayout &offsets = ws == 8 ? Msg64 : Msg32;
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
    descriptors.add(nf, false);
    struct stat st;

    if (fstat(nf, &st) == 0 && S_ISSOCK(st.st_mode))
      descriptors.markSocket(nf);
  }

  return n;
}
