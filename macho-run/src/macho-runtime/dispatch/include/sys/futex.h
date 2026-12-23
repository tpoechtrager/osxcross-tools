/* futex() as libdispatch calls it on OpenBSD, on the wait and wake calls of the loader. */
#ifndef EMU_SYS_FUTEX_H
#define EMU_SYS_FUTEX_H
#define FUTEX_WAIT 1
#define FUTEX_WAKE 2
#define FUTEX_PRIVATE_FLAG 128
#define DISPATCH_EMU_FUTEX_SIGNALS 256 /* a signal ends the wait with EINTR: for waits of the program, not for the locks of libdispatch */

extern int emu_fwait(volatile void* addr, unsigned val, unsigned long us); /* 0 woken, 1 timeout, 2 the word differs */
extern int emu_fwait_sig(volatile void* addr, unsigned val, unsigned long us); /* and 3 after a signal */
extern int emu_fwake(volatile void* addr, long n);
extern void _dispatch_emu_will_block(void); /* workqueue.c */

static inline int futex(volatile uint32_t* addr, int op, int val, const struct timespec* timeout, volatile uint32_t* addr2) {
  (void)addr2;
  if ((op & ~FUTEX_PRIVATE_FLAG) == FUTEX_WAKE)
    return emu_fwake(addr, val == INT_MAX ? -1 : val);
  if (*addr != (uint32_t)val) {
    errno = EAGAIN;
    return -1;
  }
  _dispatch_emu_will_block();
  unsigned long us = (unsigned long)-1;
  if (timeout) {
    unsigned long long t = (unsigned long long)timeout->tv_sec * 1000000ULL + (unsigned long long)timeout->tv_nsec / 1000;
    us = t >= 0xfffffff0ULL ? 0xfffffff0UL : (unsigned long)t;
  }
  switch ((op & DISPATCH_EMU_FUTEX_SIGNALS ? emu_fwait_sig : emu_fwait)(addr, (unsigned)val, us)) {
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
