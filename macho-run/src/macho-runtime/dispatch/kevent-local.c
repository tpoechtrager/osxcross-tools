/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The kqueue of libdispatch, in the process: the C library has no kevent system call. It knows the filters that
   libdispatch needs for its manager thread and for the simple sources: EVFILT_USER (the wake-up of the manager),
   EVFILT_TIMER (the timers of dispatch_after and of timer sources, with the clock flags of Darwin), EVFILT_READ
   and EVFILT_WRITE (descriptors, through poll), EVFILT_MACHPORT (a message waits in a port or port set; the event
   carries no message) and EVFILT_MRUN_MACH_SEND (the port of a send right died). Other filters fail with ENOTSUP. One
   kqueue per process: libdispatch creates one.

   A wait sleeps on a futex word that every change and trigger of another thread changes, with the timeout of the
   next timer: the loader then advances the clock of green threads and Unicorn to it, which a thread that waits in
   poll prevents. So descriptors are polled without a timeout, every millisecond while there are any. With Mach ports,
   the C library waits instead (mrun_mach_wait), as messages of other processes come through a socket.

   After pthread_exit in main, the manager thread keeps the program running while it waits for something: a timer, a
   descriptor or a port, or a source whose filter fails here and that never fires. On macOS (27.3.1), sources do not:
   whether and when the program ends depends on how many workers the kernel has started. */
#include "../include/mrun-fork.h"
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>

#include "darwin-compat.h"

#define DISPATCH_MACH_SEND_DEAD 1 /* <dispatch/source.h> */

extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);

struct knote {
  struct knote* next;
  int16_t filter;
  uintptr_t ident;
  uint16_t flags;   /* EV_ONESHOT, EV_CLEAR, EV_DISPATCH as given */
  uint32_t fflags;
  int64_t data;
  void* udata;
  int enabled;
  int triggered;    /* EVFILT_USER */
  uint32_t ufflags; /* EVFILT_USER: the fflags that the triggers set */
  uint64_t due;     /* EVFILT_TIMER: the deadline in ns of now_ns() */
  uint64_t period;  /* EVFILT_TIMER: ns, 0 for an absolute or one-shot timer */
  int slot;         /* EVFILT_READ and EVFILT_WRITE: its entry in the last list of a wait for poll */
  unsigned long long port_id; /* Mach filters: what the name stands for */
  int gone;         /* Mach filters: the port is gone or, for a send right, its death is reported */
};

static volatile int kq_lock;
MRUN_FORK_LOCK(kq_lock, MRUN_RANK_OUTER);
static struct knote* knotes;
static int kq_fd = -1;
static volatile int seq; /* the futex word of the waits */
static int unsupported;       /* there was a source with a filter that is not supported */
static int mach_used;         /* there was a knote with a Mach filter: mrun_mach_wait waits, not mrun_fwait */

static uint64_t mach_ns(uint64_t t) {
  mach_timebase_info_data_t tb; /* not cached: threads would need memory order, and the call only fills it */

  mach_timebase_info(&tb);
  return tb.numer == tb.denom ? t : t / tb.denom * tb.numer + t % tb.denom * tb.numer / tb.denom;
}

static uint64_t now_ns(void) { /* the clock of the deadlines: mach_continuous_time in ns */
  return mach_ns(mach_continuous_time());
}

static uint64_t wall_ns(void) {
  struct timeval tv;
  gettimeofday(&tv, 0);
  return (uint64_t)tv.tv_sec * 1000000000ULL + (uint64_t)tv.tv_usec * 1000;
}

/* The deadline of a timer in now_ns() (Darwin's rules for the unit and the clock of the fflags). */
static void timer_set(struct knote* kn) {
  uint32_t ff = kn->fflags;
  int64_t d = kn->data < 0 ? 0 : kn->data;
  uint64_t now = now_ns();

  if (ff & NOTE_ABSOLUTE) {
    uint64_t left;
    kn->period = 0;
    if (ff & NOTE_MACHTIME) {
      uint64_t t = (ff & NOTE_MACH_CONTINUOUS_TIME) ? mach_continuous_time() : mach_absolute_time();
      left = (uint64_t)d > t ? mach_ns((uint64_t)d - t) : 0;
    } else {
      uint64_t mul = (ff & NOTE_SECONDS) ? 1000000000ULL : (ff & NOTE_USECONDS) ? 1000 : (ff & NOTE_NSECONDS) ? 1 : 1000000;
      uint64_t t = (uint64_t)d * mul, w = wall_ns();
      left = t > w ? t - w : 0;
    }
    kn->due = now + left;
    return;
  }
  uint64_t ns;
  if (ff & NOTE_MACHTIME)
    ns = mach_ns((uint64_t)d);
  else
    ns = (uint64_t)d * ((ff & NOTE_SECONDS) ? 1000000000ULL : (ff & NOTE_USECONDS) ? 1000 : (ff & NOTE_NSECONDS) ? 1 : 1000000);
  kn->period = ns ? ns : 1;
  kn->due = now + ns;
}

static int is_mach(int16_t filter) {
  return filter == EVFILT_MACHPORT || filter == EVFILT_MRUN_MACH_SEND;
}

/* A Mach name may have several knotes: those of ports that are gone, and one for what it stands for now. */
static struct knote* find(int16_t filter, uintptr_t ident, void* udata, struct knote*** link) {
  struct knote** p;
  for (p = &knotes; *p; p = &(*p)->next)
    if ((*p)->filter == filter && (*p)->ident == ident && (!is_mach(filter) || (*p)->udata == udata))
      break;
  if (link)
    *link = p;
  return *p;
}

extern int mrun_manager_idle(int idle); /* pthread-stubs.c */
extern void mrun_manager_is_last(void);
extern int mrun_fwait(volatile void* addr, unsigned val, unsigned long us);
extern int mrun_fwake(volatile void* addr, long n);

static void wake(void) {
  if (__atomic_load_n(&mach_used, __ATOMIC_SEQ_CST)) {
    mrun_mach_wake(&seq);
    return;
  }
  __atomic_add_fetch(&seq, 1, __ATOMIC_SEQ_CST);
  mrun_fwake(&seq, -1);
}

int _dispatch_mrun_kqueue(void) {
  /* A descriptor for libdispatch to keep; the events do not go through it. */
  mrun_lock(&kq_lock);
  if (kq_fd < 0)
    kq_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
  mrun_unlock(&kq_lock);
  return kq_fd;
}

/* Whether the port of KN has an event. DUE: see mrun_mach_poll. */
static int poll_port(struct knote* kn, unsigned long long* due) {
  unsigned long long none = 0;

  if (kn->gone)
    return 0;
  int r = mrun_mach_poll((mach_port_t)kn->ident, kn->filter == EVFILT_MRUN_MACH_SEND, &kn->port_id, due ? due : &none,
                         &seq);
  if (r < 0)
    kn->gone = 1;
  return r > 0;
}

bool _dispatch_mrun_mach_gone(const struct kevent* ke) {
  bool gone = false;

  if (!is_mach(ke->filter))
    return false;
  mrun_lock(&kq_lock);
  struct knote* kn = find(ke->filter, ke->ident, ke->udata, 0);
  if (kn) {
    poll_port(kn, 0);
    gone = kn->gone;
  }
  mrun_unlock(&kq_lock);
  return gone;
}

/* Apply one change. Returns 0 or an errno value. */
static int change(const struct kevent* ke) {
  struct knote** link;
  struct knote* kn = find(ke->filter, ke->ident, ke->udata, &link);

  switch (ke->filter) {
    case EVFILT_USER:
    case EVFILT_TIMER:
    case EVFILT_READ:
    case EVFILT_WRITE:
    case EVFILT_MACHPORT:
    case EVFILT_MRUN_MACH_SEND:
      break;
    default:
      if (ke->flags & EV_ADD)
        unsupported = 1;
      return ENOTSUP;
  }
  if (ke->flags & EV_DELETE) {
    if (!kn)
      return ENOENT;
    *link = kn->next;
    free(kn);
    return 0;
  }
  if (ke->flags & EV_ADD) {
    if (!kn) {
      if (!(kn = calloc(1, sizeof(*kn))))
        return ENOMEM;
      kn->filter = ke->filter;
      kn->ident = ke->ident;
      kn->next = knotes;
      knotes = kn;
    }
    if (is_mach(kn->filter)) {
      /* An old knote here belongs to a source that is gone: libdispatch drops the pending EV_DELETE when a new muxnote
         gets the address of the old one. */
      __atomic_store_n(&mach_used, 1, __ATOMIC_SEQ_CST);
      kn->udata = ke->udata;
      kn->port_id = 0;
      kn->gone = 0;
      poll_port(kn, 0);
    }
    kn->flags = ke->flags & (EV_ONESHOT | EV_CLEAR | EV_DISPATCH);
    kn->udata = ke->udata;
    kn->enabled = 1;
    if (ke->filter != EVFILT_USER) {
      kn->fflags = ke->fflags;
      kn->data = ke->data;
    }
#ifndef __LP64__
    if (ke->filter == EVFILT_TIMER) /* the address of the deadline (event_kevent.c) */
      kn->data = *(const int64_t*)ke->data;
#endif
    if (ke->filter == EVFILT_TIMER)
      timer_set(kn);
  } else if (!kn) {
    return ENOENT;
  }
  if (ke->flags & EV_ENABLE)
    kn->enabled = 1;
  if (ke->flags & EV_DISABLE)
    kn->enabled = 0;
  if (ke->filter == EVFILT_USER) {
    uint32_t v = ke->fflags & NOTE_FFLAGSMASK;
    switch (ke->fflags & NOTE_FFCTRLMASK) {
      case NOTE_FFAND:
        kn->ufflags &= v;
        break;
      case NOTE_FFOR:
        kn->ufflags |= v;
        break;
      case NOTE_FFCOPY:
        kn->ufflags = v;
        break;
    }
    if (ke->fflags & NOTE_TRIGGER)
      kn->triggered = 1;
  }
  return 0;
}

static void after_delivery(struct knote* kn) {
  if (kn->flags & EV_ONESHOT) {
    struct knote** link;
    find(kn->filter, kn->ident, kn->udata, &link);
    *link = kn->next;
    free(kn);
    return;
  }
  if (kn->flags & EV_DISPATCH)
    kn->enabled = 0;
}

/* A list of descriptors for poll that grows with the number of knotes. FIRST is the buffer of the caller. */
struct pollset {
  struct pollfd* fds;
  size_t n, cap;
  struct pollfd first[64];
};

static int pollset_add(struct pollset* set, int fd, short events) {
  if (set->n == set->cap) {
    size_t cap = set->cap * 2;
    struct pollfd* p = malloc(cap * sizeof(*p));
    if (!p)
      return -1; /* the rest is polled when there is memory again */
    memcpy(p, set->fds, set->n * sizeof(*p));
    if (set->fds != set->first)
      free(set->fds);
    set->fds = p;
    set->cap = cap;
  }
  set->fds[set->n] = (struct pollfd){.fd = fd, .events = events};
  return (int)set->n++;
}

/* poll without a wait. Each call takes at most FD_SETSIZE entries, which poll accepts whatever the limit of
   descriptors of the program is: a descriptor with a read and a write source has two entries. */
static int pollset_poll(struct pollset* set) {
  int ready = 0;
  for (size_t at = 0; at < set->n; at += FD_SETSIZE) {
    size_t n = set->n - at < FD_SETSIZE ? set->n - at : FD_SETSIZE;
    int r = poll(set->fds + at, (nfds_t)n, 0);
    if (r > 0)
      ready += r;
  }
  return ready;
}

/* Collect the events that are ready. With poll: the descriptors of EVFILT_READ and EVFILT_WRITE that poll
   reported in pfd. The list may have changed since pfd was built, so each entry is checked. *mach_due: see mrun_mach_poll. Returns the number of events written to out. */
static int collect(struct kevent* out, int n_out, struct pollfd* pfd, int npfd, unsigned long long* mach_due) {
  int n = 0;
  uint64_t now = now_ns();
  struct knote *kn, *next;

  for (kn = knotes; kn && n < n_out; kn = next) {
    next = kn->next;
    int ready = 0;
    int64_t data = 0;
    uint16_t fl = 0;
    uint32_t ff = 0;

    if (kn->filter == EVFILT_READ || kn->filter == EVFILT_WRITE) {
      struct pollfd* p = 0;
      short ev = kn->filter == EVFILT_READ ? POLLIN : POLLOUT;
      if (kn->enabled && kn->slot >= 0 && kn->slot < npfd && pfd[kn->slot].fd == (int)kn->ident &&
          pfd[kn->slot].events == ev)
        p = &pfd[kn->slot];
      if (p && p->revents) {
        ready = 1;
        if (p->revents & (POLLHUP | POLLERR))
          fl |= EV_EOF;
        if (kn->filter == EVFILT_READ) {
          int avail = 0;
          if (ioctl((int)kn->ident, FIONREAD, &avail) == 0)
            data = avail;
          if (!data && !(fl & EV_EOF))
            data = 1;
        } else {
          data = PIPE_BUF;
        }
      }
    } else if (!kn->enabled) {
      continue;
    } else if (kn->filter == EVFILT_USER) {
      if (kn->triggered) {
        ready = 1;
        ff = kn->ufflags;
        if (kn->flags & EV_CLEAR) {
          kn->triggered = 0;
          kn->ufflags = 0;
        }
      }
    } else if (kn->filter == EVFILT_TIMER) {
      if (kn->due <= now) {
        ready = 1;
        data = 1;
        if (kn->period) {
          uint64_t late = (now - kn->due) / kn->period;
          data += (int64_t)late;
          kn->due += (late + 1) * kn->period;
        }
      }
    } else if (poll_port(kn, mach_due)) {
      ready = 1;
      if (kn->filter == EVFILT_MRUN_MACH_SEND) {
        ff = DISPATCH_MACH_SEND_DEAD;
        kn->gone = 1;
      }
    }
    if (!ready)
      continue;
    out[n] = (struct kevent){.ident = kn->ident, .filter = kn->filter, .flags = (uint16_t)(kn->flags | fl), .fflags = ff,
                             .data = (intptr_t)data, .udata = kn->udata};
    n++;
    after_delivery(kn);
  }
  return n;
}

int _dispatch_mrun_kevent(int kq, const struct kevent* changes, int n_changes, struct kevent* out, int n_out,
                          const struct timespec* timeout) {
  int n = 0, woke = 0;

  if (kq != kq_fd || kq < 0) {
    errno = EBADF;
    return -1;
  }
  mrun_lock(&kq_lock);
  if (n_changes)
    mrun_manager_idle(0);
  for (int i = 0; i < n_changes; i++) {
    int err = change(&changes[i]);
    woke = 1; /* a wait of another thread looks at the list again */
    if (err || (changes[i].flags & EV_RECEIPT)) {
      if (n >= n_out) {
        mrun_unlock(&kq_lock);
        errno = err;
        return -1;
      }
      out[n] = changes[i];
      out[n].flags = EV_ERROR;
      out[n].data = err;
      n++;
    }
  }
  mrun_unlock(&kq_lock);
  if (woke)
    wake();
  if (n || !n_out)
    return n;

  uint64_t limit = (uint64_t)-1;
  if (timeout)
    limit = now_ns() + (uint64_t)timeout->tv_sec * 1000000000ULL + (uint64_t)timeout->tv_nsec;
  struct pollset set;
  set.fds = set.first;
  set.cap = sizeof(set.first) / sizeof(set.first[0]);
  for (;;) {
    set.n = 0;
    uint64_t due = limit;

    mrun_lock(&kq_lock);
    int s = seq, ports = mach_used, idle = !timeout && !unsupported;
    unsigned long long mach_due = 0;
    for (struct knote* kn = knotes; kn; kn = kn->next) {
      if ((kn->filter == EVFILT_READ || kn->filter == EVFILT_WRITE) && kn->enabled)
        kn->slot = pollset_add(&set, (int)kn->ident, kn->filter == EVFILT_READ ? POLLIN : POLLOUT);
      if (kn->filter == EVFILT_TIMER && kn->enabled && kn->due < due)
        due = kn->due;
      if (kn->filter != EVFILT_USER && kn->enabled)
        idle = 0;
    }
    n = collect(out, n_out, 0, 0, &mach_due);
    int last = mrun_manager_idle(idle && !n);
    mrun_unlock(&kq_lock);
    if (n)
      break;
    if (last)
      mrun_manager_is_last();
    int npfd = (int)set.n;
    if (npfd) {
      if (pollset_poll(&set) > 0) {
        mrun_lock(&kq_lock);
        n = collect(out, n_out, set.fds, npfd, &mach_due);
        mrun_unlock(&kq_lock);
        if (n)
          break;
      }
    }

    uint64_t now = now_ns();
    if (mach_due) {
      uint64_t t = mach_absolute_time();
      t = now + (mach_due > t ? mach_ns(mach_due - t) : 0);
      if (t < due)
        due = t;
    }
    if (limit != (uint64_t)-1 && now >= limit)
      break;
    unsigned long us = (unsigned long)-1;
    if (due != (uint64_t)-1)
      us = due <= now ? 0 : (due - now + 999) / 1000 > 0x7ffffff0UL ? 0x7ffffff0UL : (unsigned long)((due - now + 999) / 1000);
    if (npfd && us > 1000)
      us = 1000;
    if (us && ports)
      mrun_mach_wait(&seq, s, us);
    else if (us)
      mrun_fwait(&seq, (unsigned)s, us);
  }
  if (set.fds != set.first)
    free(set.fds);
  return n;
}
