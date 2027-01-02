/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The network call of the loader (src/loader/syscalls/network/): mrun_net(op, block). BLOCK holds eight 64-bit words,
   the arguments of the function widened (pointers too). The result is a value, or -errno of Darwin. -MRUN_NET_RETRY
   is not an error: a handler with SA_RESTART interrupted the call, and it has to be repeated. */
#pragma once
#include <stdint.h>

enum {
  NET_SOCKET = 0,
  NET_SOCKETPAIR = 1,
  NET_BIND = 2,
  NET_LISTEN = 3,
  NET_ACCEPT = 4,
  NET_CONNECT = 5,
  NET_SENDTO = 6,
  NET_RECVFROM = 7,
  NET_SENDMSG = 8,
  NET_RECVMSG = 9,
  NET_SHUTDOWN = 10,
  NET_GETSOCKNAME = 11,
  NET_GETPEERNAME = 12,
  NET_SETSOCKOPT = 13,
  NET_GETSOCKOPT = 14,
  NET_POLL = 15,
  NET_IOCTL = 17,
  NET_GETADDRINFO = 18,
  NET_GETNAMEINFO = 19,
  NET_FDTABLESIZE = 20,
  NET_INTERFACES = 21,
};

#define MRUN_NET_RETRY 0x4000

extern long mrun_net(long op, void* block);

/* Calls again until the call does not ask to repeat. */
static inline long mrun_net_call(long op, uint64_t* args) {
  long r;

  do {
    r = mrun_net(op, args);
  } while (r == -MRUN_NET_RETRY);

  return r;
}

#define NETARG(x) ((uint64_t)(uintptr_t)(x))
