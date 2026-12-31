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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_BLOCKING_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_BLOCKING_H

#include "core/host-wait.h"
#include "core/machine.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"
#include <cerrno>

// A host call that can take long, or blocks and is not interrupted by signals
// of the guest. CALL must not use the state of the loader.
template <class F>
auto unlocked(Machine &machine, F call, bool prompt = true)
    -> decltype(call()) {
  HostWait w(machine, prompt);
  return call();
}

// A host call that can block and that a signal of the guest interrupts (see
// Signals::interruptCall). Returns 0 with R the result of CALL, or the result
// of the guest call when a signal ended the wait. With green threads, the
// system call starts again on a worker: nothing may have changed before this.
template <class R, class F>
int64_t blockingCall(Machine &machine, bool restartable, R &r, F call) {
  machine.syscalls().beforeWait();

  // A signal that waited for the thread to leave the C library ends the call
  // before it can block.
  if (int64_t g = machine.signals().interruptCall(restartable))
    return g;

  for (;;) {
    int e;

    {
      HostWait unlocked(machine);
      machine.signals().hostCallBegin();

      if (machine.signals().descriptorClosed()) {
        r = -1;
        e = EBADF;
      } else {
        r = call();
        e = errno;
      }

      machine.signals().hostCallEnd();
    }

    if (r < 0 && machine.signals().descriptorClosed())
      e = EBADF;

    errno = e;

    if (!(r < 0 && e == EINTR))
      return 0;

    if (int64_t g = machine.signals().interruptCall(restartable))
      return g;
  }
}

// The same for a call that also exists without waiting (TRYCALL). Green
// threads try that first.
template <class R, class F, class T>
int64_t blockingCall(Machine &machine, bool restartable, R &r, F call,
                     T tryCall) {
  if (machine.syscalls().cooperative()) {
    r = tryCall();

    if (r >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EACCES &&
                   errno != ENOMSG)) {
      return 0;
    }
  }

  return blockingCall(machine, restartable, r, call);
}

// A blocking transfer of TOTAL bytes. A signal that another thread takes can
// cut the host call short; CALL(DONE) then transfers the rest. A signal for
// this thread ends the transfer with what it has, in N, as on Darwin.
template <class F>
int64_t blockingTransfer(Machine &machine, ssize_t &n, size_t total, F call) {
  n = 0;

  for (;;) {
    ssize_t k = 0;
    const int64_t g =
        blockingCall(machine, true, k, [&] { return call((size_t)n); });

    if (g)
      return n ? 0 : g;

    if (k < 0) {
      if (!n)
        n = k;

      return 0;
    }

    n += k;

    if (!k || (size_t)n >= total || !machine.signals().callInterrupted())
      return 0;
  }
}

// A host call that does not wait. It keeps its result R when the thread has a
// signal to take; the handler runs before the guest call returns, or without
// TAKESIGNAL later, outside the C library.
template <class R, class F>
void promptCall(Machine &machine, R &r, F call, bool takeSignal = true) {
  r = unlocked(machine, call);
  int e = errno;

  if (takeSignal)
    machine.signals().interruptCall(true);

  errno = e;
}

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_BLOCKING_H
