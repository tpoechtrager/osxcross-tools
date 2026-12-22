/* kqueue, kevent and kevent64. The loader keeps the queues (src/loader/syscalls/kqueue.cpp) and takes the records
   as struct kevent64_s; struct kevent is converted here. A result of -errno becomes errno and -1. */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <time.h>

#ifndef KEVENT_FLAG_IMMEDIATE /* SDKs before macOS 10.12 and iOS 10 lack it */
#define KEVENT_FLAG_IMMEDIATE 1
#endif

extern long emu_kqueue(long op, void* block);
extern int emu_clock_ns(int id, uint64_t* ns);

#define KQ_RETRY 0x4000 /* the thread yielded to the others (green threads): call again */

enum { KQ_CREATE = 0, KQ_EVENT = 1 };

static long finish(long r) {
  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

int kqueue(void) {
  uint64_t a[8] = {0};

  return (int)finish(emu_kqueue(KQ_CREATE, a));
}

/* TIMEOUT in nanoseconds, negative for none. FLAVOR: 1 kevent, 2 kevent64 (a kqueue takes only one of them). The
   loader applies the changes in the first call only; it waits in slices while other threads run, so the time that is
   left is computed here. */
static int kevent_raw(int kq, const struct kevent64_s* ch, int nch, struct kevent64_s* ev, int nev, unsigned flags,
                      int64_t timeout, int flavor) {
  uint64_t start = 0, now = 0;

  if (timeout > 0)
    emu_clock_ns(6, &start);

  for (;;) {
    int64_t left = timeout;

    if (timeout > 0) {
      emu_clock_ns(6, &now);
      left = now - start >= (uint64_t)timeout ? 0 : timeout - (int64_t)(now - start);
    }

    uint64_t a[8] = {(uint64_t)kq, (uint64_t)(uintptr_t)ch, (uint64_t)nch, (uint64_t)(uintptr_t)ev,
                     (uint64_t)(int64_t)nev, flags, (uint64_t)left, (uint64_t)flavor};
    long r = emu_kqueue(KQ_EVENT, a);

    if (r != -KQ_RETRY)
      return (int)finish(r);

    ch = NULL;
    nch = 0;
  }
}

static int64_t timeout_ns(const struct timespec* ts) {
  if (!ts)
    return -1;

  if (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000)
    return -2;

  if (ts->tv_sec > 1000000000)
    return (int64_t)1000000000 * 1000000000;

  return (int64_t)ts->tv_sec * 1000000000 + ts->tv_nsec;
}

int kevent64(int kq, const struct kevent64_s* changelist, int nchanges, struct kevent64_s* eventlist, int nevents,
             unsigned int flags, const struct timespec* timeout) {
  int64_t t = timeout_ns(timeout);

  if (t == -2) {
    errno = EINVAL;
    return -1;
  }

  return kevent_raw(kq, changelist, nchanges, eventlist, nevents, flags, flags & KEVENT_FLAG_IMMEDIATE ? 0 : t, 2);
}

int kevent(int kq, const struct kevent* changelist, int nchanges, struct kevent* eventlist, int nevents,
           const struct timespec* timeout) {
  struct kevent64_s small[16];
  struct kevent64_s* ch = small;
  struct kevent64_s* ev = NULL;
  int64_t t = timeout_ns(timeout);
  int i, n;

  if (t == -2) {
    errno = EINVAL;
    return -1;
  }

  if (nchanges < 0) {
    errno = EINVAL;
    return -1;
  }

  if (nevents < 0)
    nevents = 0;

  if (nchanges + nevents > 16) {
    ch = malloc(sizeof *ch * (size_t)(nchanges + nevents));

    if (!ch) {
      errno = ENOMEM;
      return -1;
    }
  }

  ev = ch + nchanges;

  for (i = 0; i < nchanges; i++) {
    memset(&ch[i], 0, sizeof ch[i]);
    ch[i].ident = changelist[i].ident;
    ch[i].filter = changelist[i].filter;
    ch[i].flags = changelist[i].flags;
    ch[i].fflags = changelist[i].fflags;
    ch[i].data = changelist[i].data;
    ch[i].udata = (uint64_t)(uintptr_t)changelist[i].udata;
  }

  n = kevent_raw(kq, ch, nchanges, ev, nevents, 0, t, 1);

  for (i = 0; i < n; i++) {
    eventlist[i].ident = (uintptr_t)ev[i].ident;
    eventlist[i].filter = ev[i].filter;
    eventlist[i].flags = ev[i].flags;
    eventlist[i].fflags = ev[i].fflags;
    eventlist[i].data = (intptr_t)ev[i].data;
    eventlist[i].udata = (void*)(uintptr_t)ev[i].udata;
  }

  if (ch != small) {
    int e = errno;
    free(ch);
    errno = e;
  }

  return n;
}
