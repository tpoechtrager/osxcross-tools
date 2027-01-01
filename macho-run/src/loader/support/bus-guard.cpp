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

#include "bus-guard.h"
#include <algorithm>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

// SIGBUS for guarded(), and the copies of mapped pages that keep it from
// happening; see bus-guard.h.

thread_local sigjmp_buf *activeBusGuard;

// the handler that watchBusErrors() replaced
static struct sigaction before;
static bool (*handleOutside)(void *);

static void onBusError(int sig, siginfo_t *info, void *context) {
  if (info->si_code > 0) { // not sent with kill
    if (activeBusGuard)
      siglongjmp(*activeBusGuard, 1);

    if (handleOutside && handleOutside(info->si_addr))
      return;
  }

  // Not a SIGBUS of the loader's: do what would have happened without this
  // handler. With SIG_DFL, returning from the handler faults again and ends the
  // process; a signal sent with kill has to be raised again.
  if (before.sa_flags & SA_SIGINFO) {
    before.sa_sigaction(sig, info, context);
  } else if (before.sa_handler == SIG_DFL) {
    signal(sig, SIG_DFL);

    if (info->si_code <= 0)
      raise(sig);
  } else if (before.sa_handler != SIG_IGN) {
    before.sa_handler(sig);
  }
}

void watchBusErrors(bool (*outside)(void *)) {
  static bool installed;

  if (outside)
    handleOutside = outside;

  if (installed)
    return;

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onBusError;
  // dynarmic runs its code on a stack that needs SA_ONSTACK. SA_NODEFER:
  // siglongjmp does not restore the mask.
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
  sigemptyset(&sa.sa_mask);
  installed = sigaction(SIGBUS, &sa, &before) == 0;
}

bool guardedCopy(void *to, const void *from, size_t n) {
  return guarded([=] { memcpy(to, from, n); });
}

bool fileHas(const void *p) {
  return guarded([=] { (void)*(const volatile uint8_t *)p; });
}

bool showFileAgain(void *p, size_t n, int prot) {
#ifdef __linux__
  // An old size of 0 makes a second mapping of the same pages of the file. Only
  // shared mappings can do that.
  const size_t page = (size_t)sysconf(_SC_PAGESIZE);
  void *q = mremap((uint8_t *)p - page, 0, n + page, MREMAP_MAYMOVE);

  if (q == MAP_FAILED)
    return false;

  uint8_t *pages = (uint8_t *)q + page;

  if (mprotect(pages, n, PROT_READ) != 0 || !fileHas(pages) ||
      mprotect(pages, n, prot) != 0 ||
      mremap(pages, n, n, MREMAP_MAYMOVE | MREMAP_FIXED, p) == MAP_FAILED) {
    munmap(q, n + page);
    return false;
  }

  munmap(q, page);
  return true;
#else
  (void)p, (void)n, (void)prot;
  return false;
#endif
}

void copyInPlace(void *p, size_t n, int prot) {
#ifdef __linux__
  const size_t page = (size_t)sysconf(_SC_PAGESIZE),
               chunk = std::max<size_t>(page, 1 << 20);
  const uintptr_t start = (uintptr_t)p & ~(uintptr_t)(page - 1),
                  end = ((uintptr_t)p + n + page - 1) & ~(uintptr_t)(page - 1);

  for (uintptr_t at = start; at < end; at += chunk) {
    size_t k = std::min<size_t>(end - at, chunk);
    void *q = mmap(nullptr, k, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (q == MAP_FAILED)
      return;

    if (!guardedCopy(q, (void *)at, k)) { // the file ends in it
      const size_t all = k;

      for (k = 0;
           k < all && guardedCopy((uint8_t *)q + k, (void *)(at + k), page);
           k += page) {
      }

      munmap((uint8_t *)q + k, all - k);
    }

    if (!k)
      return;

    // the copy takes the place of the pages of the file in one step
    mprotect(q, k, prot);
    mremap(q, k, k, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)at);
  }
#else
  (void)p, (void)n, (void)prot;
#endif
}
