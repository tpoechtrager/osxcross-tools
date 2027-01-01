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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_CPU_AFFINITY_H
#define OSXCROSS_MACHO_RUN_SUPPORT_CPU_AFFINITY_H

// Keeps the loader and the native helper on one CPU where that is faster. Only
// Linux; the header is empty elsewhere.

#ifdef __linux__
#include <sched.h>
#include <sys/utsname.h>
#include <cstring>

namespace native {

// On WSL2, waking another virtual CPU for every system call of the program is
// expensive. The helper waits for the reply of the loader, so both processes
// can share one CPU.
//
// An object pins the thread that creates it to the CPU it runs on, and the
// destructor gives it the old CPU set back. On another host, or with only one
// CPU allowed, it does nothing. Each thread has at most one active object,
// which ofThread() returns and share() gives to another thread.
class RunnerAffinity {
public:
  RunnerAffinity() {
    utsname host;
    if (uname(&host) != 0 || !std::strstr(host.release, "WSL2"))
      return;

    int cpu = sched_getcpu();
    if (cpu < 0 || cpu >= CPU_SETSIZE ||
        sched_getaffinity(0, sizeof(original), &original) != 0 ||
        !CPU_ISSET(cpu, &original) || CPU_COUNT(&original) == 1) {
      return;
    }

    CPU_ZERO(&single);
    CPU_SET(cpu, &single);

    if (apply(single))
      current() = this;
  }

  ~RunnerAffinity() {
    if (current() == this) {
      current() = nullptr;
      apply(original);
    }
  }

  // The child of a fork starts on the CPU of its parent. It and its helper
  // HELPER move to another one, so that the children of one parent do not share
  // a CPU.
  void forkChild(int helper) {
    if (current() != this)
      return;

    int cpu = sched_getcpu();

    for (unsigned n = 0; n <= forks; n++) {
      do {
        cpu = (cpu + 1) % CPU_SETSIZE;
      } while (!CPU_ISSET(cpu, &original));
    }

    CPU_ZERO(&single);
    CPU_SET(cpu, &single);
    apply(single);
    sched_setaffinity(helper, sizeof(single), &single);
    forks = 0;
  }

  // Of the calling thread, for another one that takes turns with it.
  static RunnerAffinity *ofThread() { return current(); }

  static void share(RunnerAffinity *affinity) { current() = affinity; }

  // In the parent of a fork: the next child gets another CPU.
  void forkParent() { forks++; }

  // A program that the program launches may use several threads. While an
  // object of this class exists, the thread has its old CPU set again, which
  // the new program inherits, including any restrictions of taskset.
  class ForSpawn {
  public:
    ForSpawn() : runner(current()) {
      if (runner)
        apply(runner->original);
    }

    ~ForSpawn() {
      if (runner)
        apply(runner->single);
    }

  private:
    RunnerAffinity *runner;
  };

private:
  static RunnerAffinity *&current() {
    static thread_local RunnerAffinity *active = nullptr;
    return active;
  }

  static bool apply(const cpu_set_t &mask) {
    return sched_setaffinity(0, sizeof(mask), &mask) == 0;
  }

  cpu_set_t original, single;
  unsigned forks = 0; // of this process
};

} // namespace native
#endif

#endif // OSXCROSS_MACHO_RUN_SUPPORT_CPU_AFFINITY_H
