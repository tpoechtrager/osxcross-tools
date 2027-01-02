/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* futex() as libdispatch calls it on OpenBSD, on the wait and wake calls of the loader. */
#ifndef MRUN_SYS_FUTEX_H
#define MRUN_SYS_FUTEX_H
#define FUTEX_WAIT 1
#define FUTEX_WAKE 2
#define FUTEX_PRIVATE_FLAG 128
#define DISPATCH_MRUN_FUTEX_SIGNALS 256 /* a signal ends the wait with EINTR: for waits of the program, not for the locks of libdispatch */

/* 0 woken, 1 timeout, 2 the word differs, and 3 after a signal if SIGNALS. NS = -1: no timeout. */
extern int mrun_fwait_ns(volatile void* addr, unsigned val, unsigned long long ns, int signals);
extern int mrun_fwake(volatile void* addr, long n);
extern void _dispatch_mrun_will_block(void); /* workqueue.c */

static inline int futex(volatile uint32_t* addr, int op, int val, const struct timespec* timeout, volatile uint32_t* addr2) {
  (void)addr2;
  if ((op & ~FUTEX_PRIVATE_FLAG) == FUTEX_WAKE)
    return mrun_fwake(addr, val == INT_MAX ? -1 : val);
  if (*addr != (uint32_t)val) {
    errno = EAGAIN;
    return -1;
  }
  _dispatch_mrun_will_block();
  unsigned long long ns = ~0ull;
  if (timeout) {
    unsigned long long sec = timeout->tv_sec > 10000000000ll ? 10000000000ull : (unsigned long long)timeout->tv_sec;
    ns = sec * 1000000000ULL + (unsigned long long)timeout->tv_nsec;
  }
  switch (mrun_fwait_ns(addr, (unsigned)val, ns, (op & DISPATCH_MRUN_FUTEX_SIGNALS) != 0)) {
    case 0:
      return 0;
    case 1:
      errno = ETIMEDOUT;
      return -1;
    case 3:
      errno = EINTR;
      return -1;
    default:
      errno = EAGAIN;
      return -1;
  }
}
#endif
