/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* gethostid, getdomainname, adjtime, sbrk and brk, with the results that macOS 26 gives an unprivileged program. */
#include <mrun-fork.h>
#include <errno.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>

long gethostid(void) {
  return 0;
}

/* A negative LEN counts as a large one. */
int getdomainname(char* name, int len) {
  if (!len) {
    errno = ENOMEM;
    return -1;
  }
  *name = 0;
  return 0;
}

int adjtime(const struct timeval* delta, struct timeval* old) {
  (void)delta;
  (void)old;
  errno = EPERM; /* also without DELTA */
  return -1;
}

/* sbrk hands out a region of its own of 4 MB, apart from the heap of malloc. As on Darwin it cannot shrink: a
   negative increment does nothing, and brk always fails. */
enum { BREAK_REGION = 4 << 20 };

static volatile int break_lock;
MRUN_FORK_LOCK(break_lock, MRUN_RANK_VALUE);

void* sbrk(int increment) {
  static char* base;
  static unsigned long used;
  void* result = (void*)-1;

  mrun_lock(&break_lock);
  if (!base) {
    void* p = mmap(0, BREAK_REGION, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

    if (p != MAP_FAILED)
      base = p;
  }
  if (base && (increment < 0 || (unsigned long)increment <= BREAK_REGION - used)) {
    result = base + used;
    if (increment > 0)
      used += (unsigned long)increment;
  } else {
    errno = ENOMEM;
  }
  mrun_unlock(&break_lock);
  return result;
}

void* brk(const void* address) {
  (void)address;
  errno = ENOMEM;
  return (void*)-1;
}
