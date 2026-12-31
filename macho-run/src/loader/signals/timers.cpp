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
#include "core/scheduler.h"
#include "signals/host-signals.h"
#include "support/own-descriptors.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

using namespace signums;
using hostsignals::instance;

// The CPU time that ITIMER_VIRTUAL and ITIMER_PROF count: of the helper PID, or
// without one of the loader. The caller holds the loader lock and tmu. The
// timer thread has only tmu and must not open a descriptor: it would take a low
// number, which the program can use for dup2 at the same time.
void Signals::useCpuTime(int pid) {
  pid = std::max(pid, 0);

  if (pid == cpuPid)
    return;

  if (cpuStat >= 0) {
    close(cpuStat);
    cpuStat = -1;
  }

#ifdef __APPLE__
  // PID is 0: macOS has no --native, and no clock_getcpuclockid
  cpuClock = CLOCK_PROCESS_CPUTIME_ID;
#else
  clockid_t ck;
  cpuClock =
      pid && clock_getcpuclockid(pid, &ck) == 0 ? ck : CLOCK_PROCESS_CPUTIME_ID;
#endif
  cpuPid = pid;

  if (pid) {
    LoaderFdLimit raised;
    cpuStat = loaderFd(open(("/proc/" + std::to_string(pid) + "/stat").c_str(),
                            O_RDONLY | O_CLOEXEC));
  }
}

// The CPU time of the program: of the helper of --native, else of the loader,
// which runs the program under Unicorn. USER_ONLY (ITIMER_VIRTUAL): the user
// time; of the helper from /proc/<pid>/stat (clock ticks).
double Signals::cpuNow(bool userOnly) {
  timespec ts;

  if (userOnly && cpuPid > 0) {
    char buf[1024];
    ssize_t n = pread(cpuStat, buf, sizeof buf - 1, 0);
    const char *p = n > 0 ? (buf[n] = 0, strrchr(buf, ')')) : nullptr;
    unsigned long utime = 0;

    // After the name: state, then fields 4 to 13, then utime (field 14).
    if (p && sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu",
                    &utime) == 1) {
      return (double)utime / sysconf(_SC_CLK_TCK);
    }

    return 0;
  }

  if (userOnly) {
    rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6;
  }

  if (clock_gettime(cpuClock, &ts) != 0)
    return 0;

  return ts.tv_sec + ts.tv_nsec / 1e9;
}

double Signals::now() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9 + m.scheduler().virtualSkew();
}

void Signals::startWatcher() {
  if (watcher.joinable())
    return;

  interruptible = true;

  if (wakeFd[0] < 0) {
    LoaderFdLimit raised;

    if (pipe(wakeFd) != 0)
      throw Fail(EXIT_INTERNAL, "pipe failed");

    for (int &fd : wakeFd) {
      fd = loaderFd(fd);
      fcntl(fd, F_SETFD, FD_CLOEXEC);
      fcntl(fd, F_SETFL, O_NONBLOCK);
    }
  }

  m.cpu().allowKicks();
  instance = this;
  quit = false;
  watcher = std::thread([this] { watch(); });
}

// How often threads inside the C library are interrupted while a signal waits.
// The helper answers such an interruption itself (Cpu::holdSignal), which takes
// a few microseconds.
const double PROBE = 0.00005;

// A thread was interrupted. REFUSAL: a signal waits because the thread is
// inside the C library. The program runs a while before the next interruption
// for the timer or for waiting signals: one that comes at once finds the thread
// at the same instruction, and the program stops. The pause depends on how long
// the interruption took, as slow CPUs need up to half a millisecond for one.
// The caller holds tmu.
void Signals::interrupted(bool refusal) {
  const double t = now();
  const double cost = std::min(std::max(t - kickedAt, 0.00002), 0.0005);

  runUntil = t + 2 * cost;

  if (refusal)
    repeatAt = t + (m.cpu().realThreads() ? PROBE : 3 * cost);
}

// A timer of the loader fired. The caller holds tmu.
void Signals::timerFired(int sig) {
  hostPending.fetch_or(bit(sig));

  if (!(refused & bit(sig))) {
    fresh = true;
    repeatAt = std::min(repeatAt, runUntil);
  }
}

// Wakes up for the timer, a signal of the host or a signal that waits, and
// interrupts the CPU so that the loader gets the thread. An interruption can be
// lost (Unicorn forgets a stop that comes just before it starts): while signals
// wait to be taken, the thread tries again, at the latest after a millisecond.
void Signals::watch() {
  std::unique_lock<std::mutex> l(tmu);
  // host calls to interrupt again: a host signal can come just before the call
  // blocks
  int again = 0;
  double hostCallsAt = 0; // when they are due

  while (!quit) {
    bool kick = urgent.exchange(false);

    Kqueues::notifyNoted();
    fireTimerLocked();

    // ITIMER_VIRTUAL: SIGVTALRM, ITIMER_PROF: SIGPROF, from the program itself
    for (int k = 0; k < 2; k++) {
      double c = cpuAt[k] > 0 ? cpuNow(k == 0) : 0;

      if (cpuAt[k] > 0 && c >= cpuAt[k]) {
        int sig = k ? D_PROF : D_VTALRM;
        hostInfo[sig].code = 0;
        hostInfo[sig].pid = getpid();
        hostInfo[sig].uid = getuid();
        timerFired(sig);
        cpuAt[k] =
            cpuInterval[k] > 0 ? std::max(cpuAt[k] + cpuInterval[k], c) : 0;
      }
    }

    const double t = now();
    const bool waiting = hostPending.load() || !kickIds.empty();

    if (kick || (waiting && t >= repeatAt)) {
      if (kick || fresh) {
        m.cpu().newSignal();
        fresh = false;
        hostCallsAt = 0;
      }

      again = 10;
      kickedAt = t;
      repeatAt = t + (refused && m.cpu().realThreads() ? PROBE : 0.001);
      stopped = true;

      if (kickIds.empty() || hostPending.load())
        m.cpu().kick();

      for (uint64_t id : kickIds)
        m.cpu().kickThread(id);

      tcv.notify_all();
    }

    if ((waitsEnd || again > 0) && t >= hostCallsAt) {
      again = std::max(again - 1, 0);
      hostCallsAt = t + 0.002;
      interruptHostCalls();
    }

    double wait = 1.0;

    if (timerAt > 0)
      wait = std::min(wait, timerAt - now());

    if (cpuAt[0] > 0 || cpuAt[1] > 0) // the CPU time is polled
      wait = std::min(wait, 0.002);

    if (waitsEnd || again > 0)
      wait = std::min(wait, hostCallsAt - now());

    if (waiting)
      wait = std::min(wait, repeatAt - now());

    l.unlock();
    pollfd p = {wakeFd[0], POLLIN, 0};
#ifdef __APPLE__
    poll(&p, 1, wait > 0 ? (int)(wait * 1000) + 1 : 0);
#else
    wait = std::max(wait, 0.0);
    timespec ts = {(time_t)wait, (long)((wait - (time_t)wait) * 1e9)};
    ppoll(&p, 1, &ts, nullptr);
#endif
    char buf[64];

    while (read(wakeFd[0], buf, sizeof buf) > 0) {
    }

    l.lock();
  }
}

// The caller holds tmu.
bool Signals::fireTimerLocked() {
  if (timerAt > 0 && now() >= timerAt) {
    Kqueues::noteSignal(D_ALRM); // before hostPending, as in hostArrived
    timerFired(D_ALRM);
    Kqueues::notifyNoted();
    timerAt = timerInterval > 0 ? std::max(timerAt + timerInterval, now()) : 0;
    return true;
  }

  return false;
}

double Signals::nextTimer() {
  std::lock_guard<std::mutex> l(tmu);
  return timerAt;
}

void Signals::fireTimer() {
  std::lock_guard<std::mutex> l(tmu);
  fireTimerLocked();
}
