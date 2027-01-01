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

#include "core/machine.h"
#include "signals/numbers.h"
#include "signals/signals.h"
#include "core/call-workers.h"
#include "signals/host-signals.h"
#include "support/terminal-settings.h"
#include "syscalls/syscalls.h"
#include <atomic>
#include <cerrno>
#include <cstring>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace signums;
using hostsignals::instance;
using hostsignals::signalInCall;

namespace hostsignals {

Signals *instance;
thread_local volatile sig_atomic_t signalInCall;

// Async-signal-safe: sets a flag of this thread.
void onInterrupt(int) { signalInCall = 1; }

} // namespace hostsignals

namespace {
// The helper while the loader reaps for SA_NOCLDWAIT, else 0. And whether it
// has reaped since the last dropReaped().
std::atomic<pid_t> reapExcept{0};
std::atomic<bool> reaped{false};

// With --native the host cannot reap for the program: the helper is a child of
// the loader too, and the loader needs its status. All its other children are
// children of the program.
void reapChildren(pid_t helper) {
  for (;;) {
    siginfo_t si;
    si.si_pid = 0;

    if (waitid(P_ALL, 0, &si, WEXITED | WNOHANG | WNOWAIT) != 0 || !si.si_pid ||
        si.si_pid == helper ||
        waitpid(si.si_pid, nullptr, WNOHANG) != si.si_pid) {
      return;
    }

    reaped = true;
  }
}

// Async-signal-safe: errno, fromHost, reapChildren (waitid, waitpid and an
// atomic), hostArrived and the flag of this thread.
void onHostSignal(int hs, siginfo_t *si, void *) {
  int saved = errno;
  int sig = Signals::fromHost(hs);

  if (sig == D_CHLD && reapExcept)
    reapChildren(reapExcept);

  if (sig && instance)
    instance->hostArrived(sig, si);

  signalInCall = 1;
  errno = saved;
}
} // namespace

// Darwin gives si_code 0 for kill, and for SIGCHLD the CLD_ codes (the same
// numbers as on Linux) with the status of the child: the exit status, or the
// signal number of Darwin.
void Signals::hostArrived(int sig, const siginfo_t *si) {
  HostInfo &h = hostInfo[sig];
  int status = si->si_status;

  if (sig == D_CHLD && si->si_code == CLD_CONTINUED)
    return; // Darwin sends no SIGCHLD when a child continues

  if (sig == D_CHLD && si->si_code != CLD_EXITED) {
    int d = fromHost(status);
    status = d ? d : status;
  }

  h.code = sig == D_CHLD ? si->si_code : 0;
  h.pid = si->si_pid;
  h.uid = si->si_uid;
  h.status = status;
  // before hostPending: a kevent that takes the signal must also see the count
  Kqueues::noteSignal(sig);
  hostPending.fetch_or(bit(sig));

  if (!(refused & bit(sig)))
    urgent = true;

  wake();
}

void Signals::wake() {
  if (wakeFd[1] >= 0) {
    char c = 0;
    ssize_t n = write(wakeFd[1], &c, 1);
    (void)n;
  }
}

void Signals::setHostAction(int sig) {
  int hs = toHost(sig);

  if (!hs || !forwarded(sig))
    return;

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sigfillset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_SIGINFO;

  // The host reaps the children itself with SA_NOCLDWAIT, as xnu does. Not with
  // --native: the helper is a child of the loader, which needs its status, so
  // the handler of the loader reaps the others. Linux also reaps with SIG_IGN.
  const bool reapsHelper = sig == D_CHLD && m.options().native;
  const bool reaps =
      reapsHelper && (chldFlags & D_SA_NOCLDWAIT) && m.cpu().hostPid() > 0;

  if (sig == D_CHLD) {
    sa.sa_flags |=
        (chldFlags & D_SA_NOCLDSTOP ? SA_NOCLDSTOP : 0) |
        (chldFlags & D_SA_NOCLDWAIT && !reapsHelper ? SA_NOCLDWAIT : 0);
  }

  // An ignored signal, or one whose default is to ignore it, still counts for a
  // kqueue (watchSignal); collectHost drops it again.
  bool counted = kqWatched & bit(sig) && sig != D_PIPE &&
                 (act[sig].handler == 1 ||
                  (act[sig].handler == 0 && (sig == D_URG || sig == D_CHLD ||
                                             sig == D_IO || sig == D_WINCH)));

  if (sig == D_CHLD)
    reapExcept = reaps ? m.cpu().hostPid() : 0;

  if (counted) {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  } else if (reaps && act[sig].handler <= 1) {
    instance = this;
    sa.sa_sigaction = onHostSignal;

    // A thread that already waits for any child has to learn that the last one
    // is gone.
    if (m.syscalls().childProcesses().waitingForChildren())
      startWatcher();
  } else if (sig == D_PIPE) {
    // main(): a write to a closed pipe fails with EPIPE; sigpipe() sends the
    // signal
    sa.sa_handler = SIG_IGN;
  } else if (act[sig].handler == 0 && (heldBack & bit(sig)) && acts(sig)) {
    // the signal waits in hostPending until a thread unblocks it
    instance = this;
    sa.sa_sigaction = onHostSignal;
  } else if (act[sig].handler == 0) {
    sa.sa_handler = terminal::defaultHandler(hs);
  } else if (act[sig].handler == 1) {
    // SIG_DFL ignores SIGCHLD too, and the host does not reap the children.
    sa.sa_handler =
        reapsHelper || (sig == D_CHLD && !(chldFlags & D_SA_NOCLDWAIT))
            ? SIG_DFL
            : SIG_IGN;
  } else {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  }

  sigaction(hs, &sa, nullptr);
}

// After a change of a mask. The host does not know the masks: its default
// action would end or stop the program although every thread blocks the signal.
// SIGTTIN and SIGTTOU are blocked on the host, because its terminal calls
// depend on it: a background process that blocks SIGTTOU may call tcsetpgrp, as
// the shells do, and gets no signal. With 'later', a mask of the host that the
// thread sets afterwards, they are blocked and unblocked in that one.
void Signals::masksChanged(sigset_t *later) {
  uint32_t all = ~Unblockable;

  for (auto &kv : threads)
    all &= kv.second.mask;

  const uint32_t terminal = bit(D_TTIN) | bit(D_TTOU);
  auto self = threads.find(curId());
  // this thread of the loader works for one thread
  const bool own = m.cpu().realThreads() || CallWorkers::onWorker();
  const uint32_t mask = own && self != threads.end() ? self->second.mask : all;
  // the terminal signals that this thread of the loader blocks; ~0: unknown
  static thread_local uint32_t onHost = ~0u;

  if ((mask & terminal) != onHost) {
    onHost = mask & terminal;

    for (int sig : {D_TTIN, D_TTOU}) {
      sigset_t s;
      sigemptyset(&s);
      sigaddset(&s, toHost(sig));

      if (!later) {
        pthread_sigmask(onHost & bit(sig) ? SIG_BLOCK : SIG_UNBLOCK, &s,
                        nullptr);
      } else if (onHost & bit(sig)) {
        sigaddset(later, toHost(sig));
      } else {
        sigdelset(later, toHost(sig));
      }
    }
  }

  const uint32_t changed = (all ^ heldBack) & ~terminal;
  heldBack = all;

  for (int sig = 1; changed && sig < SIGNAL_COUNT; sig++)
    if ((changed & bit(sig)) && act[sig].handler == 0 && acts(sig))
      setHostAction(sig);
}

void Signals::watchSignal(int sig) {
  if (sig > 0 && sig < SIGNAL_COUNT && !(kqWatched & bit(sig))) {
    kqWatched |= bit(sig);
    setHostAction(sig);
  }
}

void Signals::dropReaped() {
  if (reaped.exchange(false))
    m.syscalls().childProcesses().forgetReaped();
}

bool Signals::hostSignalsPossible() {
  for (int sig = 1; sig < SIGNAL_COUNT; sig++)
    if (forwarded(sig) && act[sig].handler > 1)
      return true;

  return false;
}

bool Signals::canArrive(uint32_t set) {
  for (int sig = 1; sig < SIGNAL_COUNT; sig++) {
    // The host ignores SIGPIPE, and blocks SIGTTIN and SIGTTOU while the
    // program does.
    if ((set & bit(sig)) && forwarded(sig) && acts(sig) &&
        act[sig].handler != 1 && sig != D_PIPE && sig != D_TTIN &&
        sig != D_TTOU) {
      return true;
    }
  }

  return false;
}
