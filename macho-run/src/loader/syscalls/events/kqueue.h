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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KQUEUE_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KQUEUE_H

// kqueue and kevent of Darwin: Call::KQUEUE (kqueue.cpp).

#include <cstdint>
#include <memory>
#include <vector>
#include <poll.h>
#include <sys/stat.h>

class Machine;
class Syscalls;
struct KEvent; // struct kevent64_s of Darwin

// The kqueues of the program. Syscalls owns the one object. It has no lock of
// its own: its callers hold the lock of the loader, which kevent drops while it
// waits (blockingCall). What wakes a wait is shared with other threads and is
// atomic or has waitMu (wake-pipe.h).
class Kqueues {
public:
  Kqueues(Machine &m, Syscalls &calls);
  ~Kqueues();
  Kqueues(const Kqueues &) = delete;
  Kqueues &operator=(const Kqueues &) = delete;

  // 'op' 0: kqueue(). 'op' 1: kevent with the arguments in 'block' (see
  // macho-runtime/libc/io/kqueue.c). The result is a value, or -errno of
  // Darwin.
  int64_t call(uint64_t op, uint64_t block);

  // The program closed 'fd' (close, or dup2 onto it): a kqueue ends, and the
  // events of the descriptor go away.
  void closed(int fd);
  // Before a dup2 onto 'fd', and again with 'failed' when it failed.
  void replacing(int fd, bool failed = false);
  // The program wrote to 'fd'.
  void wrote(int fd);
  bool isKqueue(int fd) const;
  // The child of a fork has no kqueues, as on Darwin.
  void forkChild();
  // Around fork(): a thread that ends removes its pipe without the lock of the
  // loader.
  static void forkLock(bool on);

  // A signal was sent to the process (Darwin's number). Async-signal-safe: a
  // handler of the host may call it.
  static void noteSignal(int sig);
  // Wakes the threads that wait in kevent. Not from a signal handler.
  // notifyNoted does it when noteSignal has counted a signal since the last
  // call.
  static void notify();
  static void notifyNoted();

  struct Knote;
  struct Queue;

private:
  Machine &m;
  Syscalls &calls;
  std::vector<std::unique_ptr<Queue>> queues;
  uint64_t nextId = 1;
  // by the call that is deferred now (Syscalls::defer)
  bool changesMade = false;

  // ---- The queues (kqueue.cpp) ----

  Queue *find(int fd) const;
  Queue *findId(uint64_t id) const;
  int64_t create();
  int64_t kevent(const uint64_t *a);

  // ---- The changes (knote.cpp) ----

  int apply(Queue &q, const KEvent &ch);
  int attach(Queue &q, Knote &k);
  int attachDescriptor(Queue &q, Knote &k);
  int attachTransfer(Queue &q, Knote &k, const struct stat &st);
  int attachVnode(Queue &q, Knote &k, const struct stat &st);
  int attachProcess(Knote &k);
  int attachTimer(Knote &k);
  void watch(Queue &q, Knote &k);
  void unwatch(Queue &q, Knote &k);
  void detach(Queue &q, Knote &k);

  // ---- kevent (kqueue.cpp) ----

  int64_t applyChanges(Queue &q, uint64_t changes, int64_t nch, int64_t nev,
                       std::vector<KEvent> &out);
  void waitList(Queue &q, std::vector<pollfd> &pfds, double &wake, bool &slow,
                bool &settling);
  int64_t waitForHost(std::vector<pollfd> &pfds, int ms, uint64_t gen);

  // ---- The events (event-state.cpp) ----

  size_t collect(Queue &q, std::vector<KEvent> &out, size_t max);
  bool ready(Queue &q, Knote &k, short revents, KEvent &e);
  bool readyTransfer(Knote &k, short revents, KEvent &e);
  void fileState(Knote &k, bool &on, int64_t &data);
  void readState(Knote &k, short revents, bool &on, bool &eof, int64_t &data);
  void writeState(Knote &k, short revents, bool &on, bool &eof, int64_t &data);
  bool readyProcess(Knote &k, KEvent &e);
  bool readyTimer(Knote &k, KEvent &e);
  void readInotify(Queue &q);

  // The clocks of the program, in seconds.
  double mono() const;
  double real() const;
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KQUEUE_H
