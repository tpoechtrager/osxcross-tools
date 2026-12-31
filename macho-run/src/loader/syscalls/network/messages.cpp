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

// sendto, recvfrom, sendmsg and recvmsg.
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
#include <sys/socket.h>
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
// flags. The pointers have the size of the program's, so the offsets depend on
// it.
struct MsgLayout {
  int name, namelen, iov, iovlen, control, controllen, flags;
};

const MsgLayout Msg64 = {0, 8, 16, 24, 32, 40, 44};
const MsgLayout Msg32 = {0, 4, 8, 12, 16, 20, 24};

// A struct msghdr as the program passed it.
struct MsgHeader {
  const MsgLayout &offsets;
  uint8_t raw[48];
  uint64_t name, control, iov;
  uint32_t namelen, iovlen, controllen;
};

bool NetCall::loadMsgHeader(MsgHeader &msg) {
  const MsgLayout &offsets = msg.offsets;
  uint8_t *h = msg.raw;

  if (!mem.read(a[1], h, ws == 8 ? 48 : 28))
    return false;

  msg.name = msg.control = msg.iov = 0;
  memcpy(&msg.name, h + offsets.name, ws);
  memcpy(&msg.iov, h + offsets.iov, ws);
  memcpy(&msg.control, h + offsets.control, ws);
  msg.namelen = get32(h + offsets.namelen);
  msg.iovlen = get32(h + offsets.iovlen);
  msg.controllen = get32(h + offsets.controllen);
  return true;
}

// sendmsg(fd, msg, flags)
int64_t NetCall::doSendMsg() {
  int fd = (int)(int32_t)a[0];
  MsgHeader msg{ws == 8 ? Msg64 : Msg32, {}, 0, 0, 0, 0, 0, 0};

  if (!loadMsgHeader(msg))
    return -darwin::BAD_ADDRESS;

  const uint64_t name = msg.name, control = msg.control, iov = msg.iov;
  const uint32_t namelen = msg.namelen, iovlen = msg.iovlen,
                 controllen = msg.controllen;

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

  std::vector<uint8_t> cbuf;

  if (control && controllen) {
    if (int64_t r = sentControl(control, controllen, cbuf))
      return r;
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

// Writes what recvmsg received, 'n' bytes, to the program. Returns 'n' or
// -errno; the descriptors in the message are then closed.
int64_t NetCall::storeReceived(msghdr &hm, MsgHeader &msg, HostIov &data,
                               ssize_t n) {
  const std::vector<int> received = receivedDescriptors(hm);

  auto fault = [&]() -> int64_t {
    for (int nf : received)
      close(nf);

    return -darwin::BAD_ADDRESS;
  };

  if (!data.filled(std::min<size_t>(n, data.total())))
    return fault();

  uint32_t outNameLen = 0;
  int outFlags = toDarwinMsg(hm.msg_flags);

  if (msg.name && hm.msg_namelen) {
    std::vector<uint8_t> g =
        toGuestAddr((sockaddr *)hm.msg_name, hm.msg_namelen);
    uint32_t k = (uint32_t)(g.size() < msg.namelen ? g.size() : msg.namelen);

    if (k && !mem.store(msg.name, g.data(), k))
      return fault();

    outNameLen = (uint32_t)g.size();
  }

  // Convert the control messages. A descriptor that does not fit is closed
  // again and MSG_CTRUNC is set.
  std::vector<uint8_t> gc;
  std::vector<int> kept, dropped;
  receivedControl(hm, msg.controllen, gc, kept, dropped, outFlags);

  if (!gc.empty() && !mem.store(msg.control, gc.data(), gc.size()))
    return fault();

  // Write back msg_namelen, msg_controllen and msg_flags.
  put32(msg.raw + msg.offsets.namelen, outNameLen);
  put32(msg.raw + msg.offsets.controllen, (uint32_t)gc.size());
  put32(msg.raw + msg.offsets.flags, (uint32_t)outFlags);

  if (!mem.store(a[1] + msg.offsets.namelen, msg.raw + msg.offsets.namelen,
                 4) ||
      !mem.store(a[1] + msg.offsets.controllen,
                 msg.raw + msg.offsets.controllen, 4) ||
      !mem.store(a[1] + msg.offsets.flags, msg.raw + msg.offsets.flags, 4)) {
    return fault();
  }

  takeDescriptors(kept, dropped);
  return n;
}

// recvmsg(fd, msg, flags)
int64_t NetCall::doRecvMsg() {
  int fd = (int)(int32_t)a[0];
  MsgHeader msg{ws == 8 ? Msg64 : Msg32, {}, 0, 0, 0, 0, 0, 0};

  if (!loadMsgHeader(msg))
    return -darwin::BAD_ADDRESS;

  const uint64_t name = msg.name, control = msg.control, iov = msg.iov;
  const uint32_t iovlen = msg.iovlen, controllen = msg.controllen;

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

  return storeReceived(hm, msg, data, n);
}
