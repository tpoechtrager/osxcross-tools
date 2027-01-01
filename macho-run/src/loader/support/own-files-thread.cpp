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

#include "own-files-thread.h"
#include "support/own-descriptors.h"

// A pool of threads with a descriptor table of their own for
// runWithOwnFiles(), see own-files-thread.h. Only Linux has such threads.

#ifdef __linux__
#include <atomic>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <fcntl.h>
#include <mutex>
#include <pthread.h>
#include <sched.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef CLOSE_RANGE_UNSHARE
#define CLOSE_RANGE_UNSHARE (1U << 1)
#endif

namespace {

// One call of runWithOwnFiles(); it lives on the stack of the caller, which
// waits for 'done'.
struct Job {
  const std::function<void()> *call;
  bool done = false;
};

// The threads of one process. 'mu' protects the members below 'pid'.
struct Workers {
  const pid_t pid = getpid();
  std::mutex mu;
  std::condition_variable work, finished;
  std::deque<Job *> jobs;
  int free = 0;        // threads without a job
  bool shared = false; // the host does not give a thread its own table
};

// Gives the calling thread an empty descriptor table. A copy of a descriptor of
// the program would keep a pipe open that the program closes.
bool ownTable() {
#ifdef SYS_close_range
  const bool empty =
      syscall(SYS_close_range, 0U, ~0U, CLOSE_RANGE_UNSHARE) == 0;
#else
  const bool empty = false;
#endif

  if (!empty) { // before Linux 5.9
    if (unshare(CLONE_FILES) != 0)
      return false;

    for (int fd = 0; fd < 2 * fdBase(); fd++)
      close(fd);
  }

  // Else messages of the library to stderr would go into one of its own files.
  if (open("/dev/null", O_RDWR) == 0) {
    dup(0);
    dup(0);
  }

  return true;
}

// A thread of the pool: runs one job after the other, and ends when another
// thread waits for jobs already.
void *serve(void *arg) {
  Workers &w = *(Workers *)arg;
  const bool own = ownTable();
  std::unique_lock<std::mutex> l(w.mu);
  w.shared = w.shared || !own;

  for (;;) {
    while (w.jobs.empty()) {
      if (w.free > 1) { // one waiting thread is enough
        w.free--;
        return nullptr;
      }

      w.work.wait(l);
    }

    Job *j = w.jobs.front();
    w.jobs.pop_front();
    w.free--;
    l.unlock();
    (*j->call)();
    l.lock();
    j->done = true;
    w.free++;
    w.finished.notify_all();
  }
}

// The state is never freed, because the threads wait until the process ends.
Workers &workers() {
  static std::atomic<Workers *> current{nullptr};
  Workers *w = current;

  if (!w || w->pid != getpid()) { // after fork: the threads are in the parent
    Workers *fresh = new Workers;

    if (current.compare_exchange_strong(w, fresh))
      return *fresh;

    delete fresh;
  }

  return *w;
}

// Starts another thread of the pool; the caller holds w.mu.
bool startWorker(Workers &w) {
  sigset_t all, old;
  pthread_t t;
  sigfillset(&all);
  // the signals belong to the other threads
  pthread_sigmask(SIG_SETMASK, &all, &old);
  const bool ok = pthread_create(&t, nullptr, serve, &w) == 0;
  pthread_sigmask(SIG_SETMASK, &old, nullptr);

  if (ok) {
    w.free++;
    pthread_detach(t);
  }

  return ok;
}

} // namespace

void runWithOwnFiles(const std::function<void()> &call) {
  Workers &w = workers();
  Job j;
  j.call = &call;
  std::unique_lock<std::mutex> l(w.mu);

  if (w.shared || (w.free <= (int)w.jobs.size() && !startWorker(w))) {
    l.unlock();
    call();
    return;
  }

  w.jobs.push_back(&j);
  w.work.notify_one();
  w.finished.wait(l, [&] { return j.done; });
}
#else
void runWithOwnFiles(const std::function<void()> &call) { call(); }
#endif
