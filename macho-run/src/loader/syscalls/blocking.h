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

// The waits of a system call in the host: the helpers that make a host call
// while the rest of the program can go on. See
// docs/development/loader/threads.md and signals.md.
//
// A system call reads its arguments, makes its host calls through one of these
// functions and then stores its results. The host call runs without the lock of
// the loader, so it must not use the state of the loader.
//
// blockingCall and blockingTransfer can run a system call twice. Both times it
// starts from the beginning, with the same registers:
//
// - Green threads: the program runs on one thread of the loader, which must not
//   block. The first wait of a system call throws Syscalls::Deferred instead
//   (Syscalls::beforeWait). Syscalls::dispatch catches it, the program stops at
//   the system call, and a worker (CallWorkers) makes the call again. On the
//   worker nothing is deferred, and the other threads run while it waits.
// - A signal whose handler has SA_RESTART: at the result that blockingCall then
//   returns, the C library (src/macho-runtime) makes the system call again
//   after the handler. This can follow waits that have already succeeded.
//
// So whatever a system call changes before a wait must have the same effect
// when it is done a second time, or the call must remember that it has done it
// (as Kqueues::kevent does for its changes), or undo it before the wait (as
// Signals::sysSigsuspend does with the signal mask).

// Runs CALL without the lock of the loader and returns its result. For a host
// call that can take long, or that blocks and that signals of the program do
// not interrupt. It never defers: green threads that are not on a worker all
// wait for it. PROMPT: the call waits for no other process; without it, the
// native runner also watches whether the program ends meanwhile (HostWait).
template <class F>
auto unlocked(Machine &machine, F call, bool prompt = true)
    -> decltype(call()) {
  HostWait w(machine, prompt);
  return call();
}

// Runs CALL, a host call that can block, so that a signal of the program ends
// the wait. CALL returns a negative value and sets errno when it fails.
//
// Returns 0 when CALL has ended: 'r' is its result and errno its error. A
// descriptor that another thread closed meanwhile (Signals::FdWait) gives -1
// and EBADF. Any other return value is the result of the system call, which the
// caller returns to the program at once: a signal ended the wait, or was there
// before it. It is -EINTR of Darwin, or, when 'restartable' and the handler has
// SA_RESTART, -MRUN_NET_RETRY, at which the C library repeats the call.
//
// CALL can run several times: when the host call fails with EINTR and the
// calling thread of the program has no signal to take, it runs again. A call
// with a timeout has to work out the time that is left itself.
//
// Green threads that are not on a worker throw Syscalls::Deferred before
// anything happens, unless Syscalls::willNotBlock is set (see above). A caller
// sets it only for a CALL that does not block, for example with
// Syscalls::beforeTransfer.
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

// blockingCall for a host call that also has a form that does not wait,
// TRYCALL. Green threads that are not on a worker try TRYCALL first. When it
// succeeds, or fails for another reason than that it would have to wait
// (EAGAIN, EWOULDBLOCK, EACCES of a record lock, ENOMSG of msgrcv), this
// returns 0 with that result, without deferring and without looking for
// signals. TRYCALL must change nothing when it would have to wait.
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

// A blocking write or send of 'total' bytes, restartable. CALL(DONE) transfers
// from byte DONE on and returns the number of bytes, or -1 with errno. A signal
// that another thread of the program takes can cut the host call short; CALL
// then runs again for the rest. A signal for this thread ends the transfer with
// what it has, as on Darwin.
//
// Returns 0 with 'n' the number of bytes, or the failure of the first CALL with
// its errno. A later failure keeps the bytes that are transferred. Any other
// return value is the result of the system call (see blockingCall): a signal
// ended the wait before a byte was transferred.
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

// Runs CALL, a host call that does not wait for anything but may take long,
// such as a read of a file, without the lock of the loader. 'r' is its result
// and errno its error. A signal does not end the call. If the thread has one to
// take afterwards, the handler runs before the system call returns, and the
// result stays. Without 'takeSignal' the signal stays pending until the thread
// is outside the C library.
template <class R, class F>
void promptCall(Machine &machine, R &r, F call, bool takeSignal = true) {
  r = unlocked(machine, call);
  int e = errno;

  if (takeSignal)
    machine.signals().interruptCall(true);

  errno = e;
}

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_BLOCKING_H
