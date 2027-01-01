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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_BUS_GUARD_H
#define OSXCROSS_MACHO_RUN_SUPPORT_BUS_GUARD_H

#include <csetjmp>
#include <cstddef>

// Access to mapped files that survives SIGBUS. The pages of a mapped file that
// lie behind its end raise SIGBUS, and a file can get shorter at any time, also
// through another process.

// Where the handler of SIGBUS jumps for a fault of the calling thread; null
// outside of guarded(). Only guarded() sets it.
extern thread_local sigjmp_buf *activeBusGuard;

// Runs FN, which accesses mapped files and does nothing else. False when a page
// is behind the end of its file: FN has not finished then. Needs
// watchBusErrors().
template <class F> bool guarded(F fn) {
  sigjmp_buf here, *before = activeBusGuard;

  if (sigsetjmp(here, 0)) {
    activeBusGuard = before;
    return false;
  }

  activeBusGuard = &here;
  __asm__ volatile("" : : : "memory");
  fn();
  __asm__ volatile("" : : : "memory");
  activeBusGuard = before;
  return true;
}

// memcpy under guarded(): false when a page is behind the end of its file; a
// part of the bytes may have been copied then.
bool guardedCopy(void *to, const void *from, size_t n);

// The byte at P can be read.
bool fileHas(const void *p);

// Installs the handler of SIGBUS, once. OUTSIDE, when it is not null, replaces
// the one of an earlier call. It is called in the signal handler for a SIGBUS
// outside of guarded(); when it returns false, the handler that was there
// before gets the signal.
void watchBusErrors(bool (*outside)(void *address) = nullptr);

// Replaces the pages of a private mapping of a file at [P, P + N) that the file
// has with a copy of their own, with the protection PROT, so that the file
// cannot take them away any more. Linux only; elsewhere it does nothing.
void copyInPlace(void *p, size_t n, int prot);

// Maps the pages of a file at [P, P + N) again, with the protection PROT, where
// something else was mapped over a shared mapping of it. The page before P must
// still be of that mapping. False when the file does not reach P, or the host
// cannot do it.
bool showFileAgain(void *p, size_t n, int prot);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_BUS_GUARD_H
