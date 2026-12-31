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

// The accounting of the processes that the program started.
#include "core/machine.h"
#include "signals/signals.h"
#include "support/own-descriptors.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/process/children.h"
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void Children::adoptInherited() {
  pids.insert(machine.options().children.begin(),
              machine.options().children.end());
  // the loader before the execve may have reaped some after it listed them
  forgetReaped();

  // The program would get it as a child of its own from wait().
  const pid_t helper = machine.options().oldHelper;

  if (helper > 0 && waitpid(helper, nullptr, WNOHANG) == 0) {
    kill(helper, SIGKILL);
    waitpid(helper, nullptr, 0);
  }
}

void Children::forkChild() {
  pids.clear();
  earlyReaped.clear();
  starting = 1; // this call
  childWaits = 0;
  childless = false;
  childUserUs = childSystemUs = 0;
}

void Children::beginWait() {
  childWaits++;
  waitsChanged();
}

void Children::endWait() {
  childWaits--;
  waitsChanged();
}

void Children::addReapedTimes(uint64_t user, uint64_t system) {
  childUserUs += user;
  childSystemUs += system;
}

// The calls release the lock of the loader. The new process can end, and
// another thread can reap it, before they return.
Children::Starting::Starting(Children &c) : c(c) { c.starting++; }

Children::Starting::~Starting() {
  if (!--c.starting)
    c.earlyReaped.clear();

  c.waitsChanged();
}

void Children::childStarted(int pid) {
  startedChild = true;

  if (!earlyReaped.erase(pid)) {
    pids.insert(pid);
    waitsChanged();
  }

  // It may have ended and been reaped before this.
  if (machine.signals().noChildWait() && machine.options().native)
    forgetReaped();
}

void Children::childReaped(int pid) {
  if (!pids.erase(pid) && starting)
    earlyReaped.insert(pid);

  waitsChanged();
}

void Children::forgetReaped() {
  const std::set<int> all = pids;

  for (int pid : all) {
    siginfo_t si;

    if (waitid(P_PID, pid, &si, WEXITED | WNOHANG | WNOWAIT) != 0 &&
        errno == ECHILD) {
      uint64_t user = 0, system = 0; // nobody waits for it: drop them
      takeChildTimes(pid, user, system);
      childReaped(pid);
    }
  }
}

// The helper is a child of the loader too, so the host does not end a wait for
// any child with ECHILD after the last one of the program: the timer thread
// interrupts it, and sysWait returns the error.
void Children::waitsChanged() {
  const bool end = childWaits && pids.empty() && !starting;

  if (end != childless) {
    childless = end;
    machine.signals().interruptWaits(end);
  }
}

bool Children::otherProcesses() const {
  return machine.options().guestChild || startedChild || !pids.empty();
}

bool Children::childRunning() const {
  for (int pid : pids) {
    siginfo_t si;
    si.si_pid = 0;

    if (waitid(P_PID, pid, &si, WEXITED | WNOHANG | WNOWAIT) == 0 &&
        si.si_pid == 0) {
      return true;
    }
  }

  return false;
}

std::vector<int> Children::selectedChildren(int pid) const {
  std::vector<int> selected;

  for (int c : pids) {
    if (pid == -1 ||
        (pid > 0 ? c == pid : getpgid(c) == (pid ? -pid : getpgrp()))) {
      selected.push_back(c);
    }
  }

  return selected;
}

// CPU time that the kernel does not count for the children of this process:
// with --native the program of a child runs in its helper, which is not a child
// of the child's loader, or which the loader does not reap when it ends. The
// loader of the child leaves those times in a file "t<pid>" in the directory of
// the run, and the parent reads it when it reaps the child. A child that
// SIGKILL ends leaves none.
static std::string timesFile(int pid) {
  return machSessionDir() + "/t" + std::to_string(pid);
}

void Children::prepareChildTimes() {
  if (machine.options().native)
    mkdir(machSessionDir().c_str(), 0700);
}

void Children::reportTimes() {
  if (!machine.options().native || ownsMachSession())
    return; // the first process of the run has no loader that waits for it

  uint64_t user = childUserUs, system = childSystemUs;
  machine.cpu().takeHelperTimes(user, system);

  if (!user && !system)
    return;

  LoaderFdLimit raised;
  // Appended: a program that replaces itself with execve has reported before.
  int fd = open(timesFile(getpid()).c_str(),
                O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);

  if (fd >= 0) {
    dprintf(fd, "%llu %llu\n", (unsigned long long)user,
            (unsigned long long)system);
    close(fd);
  }

  childUserUs = childSystemUs = 0;
}

// The times that the reaped child 'pid' has left.
void Children::takeChildTimes(int pid, uint64_t &user, uint64_t &system) {
  if (!machine.options().native)
    return;

  const std::string path = timesFile(pid);
  LoaderFdLimit raised;
  FILE *f = fopen(path.c_str(), "re");

  if (!f)
    return;

  unsigned long long u, s;

  while (fscanf(f, "%llu %llu", &u, &s) == 2) {
    user += u;
    system += s;
  }

  fclose(f);
  unlink(path.c_str());
}
