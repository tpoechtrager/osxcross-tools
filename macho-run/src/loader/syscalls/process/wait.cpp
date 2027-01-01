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

// wait4 and waitid.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "support/process-times.h"
#include "syscalls/blocking.h"
#include "syscalls/process/process-calls.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

// What the wait of the host gave.
struct ProcessCalls::Waited {
  int status = 0;
  struct rusage usage = {};
  pid_t got = 0;
  int error = 0; // errno when 'got' is negative
};

// waitpid() that leaves the child waitable (waitid with WNOWAIT), with the
// status word of the host.
static pid_t peekChild(pid_t pid, int *status, int options) {
  siginfo_t si;
  si.si_pid = 0;

  if (waitid(pid == -1          ? P_ALL
             : pid < -1 || !pid ? P_PGID
                                : P_PID,
             pid == -1 ? 0
             : !pid    ? getpgrp()
             : pid < 0 ? -pid
                       : pid,
             &si, options | WNOWAIT) != 0) {
    return -1;
  }

  if (!si.si_pid)
    return 0;

  switch (si.si_code) {
  case CLD_EXITED:
    *status = (si.si_status & 0xff) << 8;
    break;
  case CLD_KILLED:
  case CLD_DUMPED:
    *status = si.si_status | (si.si_code == CLD_DUMPED ? 0x80 : 0);
    break;
  case CLD_CONTINUED:
    *status = 0xffff;
    break;
  default:
    *status = (si.si_status & 0xff) << 8 | 0x7f;
  }

  return si.si_pid;
}

// Reaps the child 'pid' that no wait of the program gets: its times are
// dropped.
void ProcessCalls::reapUncounted(int pid) {
  uint64_t user = 0, system = 0; // nobody waits for this child: drop them
  children.takeChildTimes(pid, user, system);
  children.childReaped(pid);
}

// SA_NOCLDWAIT with --native, where the host does not reap (see
// Signals::noChildWait): wait for the children that are meant, reap them
// without a status, and fail with ECHILD as xnu does.
int64_t ProcessCalls::reapWithoutStatus(int pid, int options) {
  bool running = false;

  for (int c : children.selectedChildren(pid)) {
    int st;
    pid_t r;

    auto wait = [&] { return wait4(c, &st, options, nullptr); };

    if (int64_t g = blockingCall(machine, true, r, wait))
      return g;

    // the handler may have reaped it
    if (r == c || (r < 0 && errno == ECHILD))
      reapUncounted(c);
    else if (r == 0) // WNOHANG: still running
      running = true;
  }

  return running ? 0 : -ECHILD;
}

int64_t ProcessCalls::waitInHost(int pid, int options, bool peek, pid_t helper,
                                 bool any, Waited &w) {
  // waitpid() without the helper: a stop or continue of it is taken and left
  // out.
  auto hostWait = [&](int o) -> pid_t {
    for (;;) {
      const pid_t r = peek ? peekChild(pid, &w.status, o)
                           : wait4(pid, &w.status, o, &w.usage);

      if (r <= 0 || r != helper || WIFEXITED(w.status) || WIFSIGNALED(w.status))
        return r;

      if (peek) {
        int ignored;
        waitpid(r, &ignored, WNOHANG | WUNTRACED | WCONTINUED);
      }
    }
  };

  // A process group: the host would go on waiting after the last child of the
  // program left the group, which it does not report. So the loader looks again
  // and again, after up to 10 ms.
  const bool looks = pid != -1 && pid <= 0 && !(options & WNOHANG);
  const bool counted = any && !looks;
  int64_t interrupted = 0;

  // A child that the call can report at once: a signal does not end the call
  // then, as on Darwin, where wait4 only sleeps when there is none. Its handler
  // runs before the call returns. A program whose signals arrive faster than it
  // takes them would otherwise never get its child.
  if (!(options & WNOHANG)) {
    w.got = hostWait(options | WNOHANG);

    if (w.got > 0) {
      machine.signals().interruptCall(true);
      return 0;
    }
  }

  if (counted)
    children.beginWait();

  for (int pause = 1;; pause = std::min(pause * 2, 10)) {
    interrupted = blockingCall(machine, true, w.got, [&]() -> pid_t {
      if (counted && children.noneLeft()) {
        errno = ECHILD;
        return -1;
      }

      return hostWait(options | (looks ? WNOHANG : 0));
    });
    w.error = errno;

    if (!looks || interrupted || w.got != 0)
      break;

    if (!children.isStarting() && children.selectedChildren(pid).empty()) {
      w.got = -1;
      w.error = ECHILD;
      break;
    }

    int slept;
    interrupted = blockingCall(machine, true, slept,
                               [&] { return poll(nullptr, 0, pause); });

    if (interrupted)
      break;
  }

  if (counted)
    children.endWait();

  return interrupted;
}

// wait4(pid, status, options, usage): Darwin's options and status word; usage
// is the 64-bit layout of macho-runtime/libc/process/process.c. With WNOWAIT
// the options are those of waitid() and no usage is given.
int64_t ProcessCalls::waitFor(uint64_t r0, uint64_t r1, uint64_t r2) {
  const uint64_t usage = machine.reg(Reg::ARG3);
  const int32_t pid = (int32_t)(r0 & 0xffffffff);
  r2 &= 0xffffffff;

  const bool peek = r2 & 0x20; // WNOWAIT, with WEXITED 4 and WSTOPPED 8

  // WNOHANG 1, WUNTRACED 2, WCONTINUED 0x10
  if (r2 & ~(peek ? 0x3full : 0x13ull))
    return -EINVAL;

  const int options = (r2 & 1 ? WNOHANG : 0) | (r2 & 0x10 ? WCONTINUED : 0) |
                      (peek ? (r2 & 4 ? WEXITED : 0) | (r2 & 8 ? WSTOPPED : 0)
                       : r2 & 2 ? WUNTRACED
                                : 0);

  // With --native the helper is a child of the loader too, and never ends
  // before it: a wait that selects it must not block on it or report it. It
  // stays in the group that the loader started in.
  const pid_t helper = machine.options().native ? machine.cpu().hostPid() : 0;
  const bool any =
      helper > 0 &&
      (pid == -1 || (pid <= 0 && getpgid(helper) == (pid ? -pid : getpgrp())));
  machine.signals().dropReaped();

  if (any && !children.isStarting() && children.selectedChildren(pid).empty())
    return -ECHILD;

  syscalls.willNotBlock = options & WNOHANG;
  syscalls.beforeWait(); // before the changes below

  if (machine.options().native && machine.signals().noChildWait())
    return reapWithoutStatus(pid, options);

  Waited w;

  if (int64_t interrupted = waitInHost(pid, options, peek, helper, any, w))
    return interrupted;

  if (w.got < 0)
    return -processError(w.error);

  // SIGCHLD was ignored, or got SA_NOCLDWAIT, while the thread waited, and the
  // host gave it the child before the handler reaped it: the child is gone
  // without a status, and the wait goes on.
  if (w.got > 0 && machine.options().native &&
      machine.signals().noChildWait() &&
      (WIFEXITED(w.status) || WIFSIGNALED(w.status))) {
    if (peek)
      waitpid(w.got, nullptr, WNOHANG);

    reapUncounted(w.got);
    return waitFor(r0, r1, r2);
  }

  if (w.got && !peek && (WIFEXITED(w.status) || WIFSIGNALED(w.status))) {
    children.childReaped(w.got);

    uint64_t user = 0, system = 0;
    children.takeChildTimes(w.got, user, system);
    children.addReapedTimes(user, system);
    addTime(w.usage.ru_utime, user);
    addTime(w.usage.ru_stime, system);
  }

  if (r1 && w.got) {
    int32_t s = Signals::darwinStatus(w.status);
    machine.mem().mustWrite(r1, &s, 4);
  }

  if (usage && w.got && !peek)
    writeUsage(usage, w.usage);

  return w.got;
}
