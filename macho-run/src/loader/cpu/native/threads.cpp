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

// Real threads of a native program: serving, stopping and starting them.

#ifdef __linux__
#include "native.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <chrono>
#include <functional>
#include <system_error>

namespace native {
// A detached thread that runs BODY. A 32-bit loader has 3 or 4 GB of addresses,
// which the usual stacks of 8 MB fill with a few hundred threads of the
// program: its threads get 512 KB.
static void startServer(std::function<void()> body) {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

  if (sizeof(void *) == 4)
    pthread_attr_setstacksize(&attr, 512 << 10);

  std::unique_ptr<std::function<void()>> arg(
      new std::function<void()>(std::move(body)));
  pthread_t t;
  const int err = pthread_create(
      &t, &attr,
      [](void *p) -> void * {
        std::unique_ptr<std::function<void()>> f(
            static_cast<std::function<void()> *>(p));
        (*f)();
        return nullptr;
      },
      arg.get());
  pthread_attr_destroy(&attr);

  if (err)
    throw std::system_error(err, std::generic_category());

  arg.release();
}

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

// ---- Real threads ----

uint64_t NativeCpu::threadId() const {
  return real && currentChannel ? currentChannel->id : 0;
}

void NativeCpu::hostWait(bool begin) {
  if (!real || !currentLock)
    return;

  if (begin) {
    threadsInHostCalls++;

    if (helperGone)
      helperGoneCv.notify_one();

    currentLock->unlock();
  } else {
    takeLock(*currentLock);
    threadsInHostCalls--;
  }
}

// A thread that receives from the helper sees its end. One that waits in a host
// call does not, and the call may never return: another thread of the loader
// then ends the program. While no thread is in a host call, it leaves that to
// the others, because the helper also ends after its last thread, whose message
// may not have been read yet. It starts with the first call that can wait: a
// loader with one thread is faster (locks and malloc).
void NativeCpu::watchProgram() {
  if (!real || !currentLock || watched)
    return;

  watched = true;

  {
    LoaderFdLimit raised;
    watchFd = loaderFd(pidFd >= 0 ? fcntl(pidFd, F_DUPFD_CLOEXEC, 0)
                                  : (int)syscall(SYS_pidfd_open, pid, 0));
  }

  if (watchFd < 0) // before Linux 5.3
    return;

  try {
    startServer([this] {
      if (!waitProcess(watchFd))
        return;

      std::unique_lock<std::mutex> l(lock);
      helperGone = true;
      helperGoneCv.wait(l, [this] { return ended || threadsInHostCalls > 0; });

      if (ended)
        return;

      endProgram(std::make_exception_ptr(helperFailure()));
      currentLock = &l; // for shutdown()
      handler->endProcess([this] { return threadsResult(); });
    });
  } catch (const std::system_error &) {
    // No more threads: as without pidfds.
  }
}

// The program ends: E is the reason (null: it called exit, all its threads
// ended or the time is over). The caller holds the lock and keeps it.
void NativeCpu::endProgram(std::exception_ptr e) {
  if (!ended) {
    ended = true;

    if (e)
      error = e;

    killHelper(false);
  }

  wakeAll();
}

void NativeCpu::wakeAll() {
  threadEndCv.notify_all();
  helperGoneCv.notify_all();
  wakeVforks();

  for (auto &kv : channels)
    kv.second->stateCv.notify_all();
}

NativeCpu::Channel *NativeCpu::findThread(uint64_t id) {
  auto it = channels.find(id);
  return it == channels.end() ? nullptr : it->second;
}

void NativeCpu::threadEnded(Channel &ch) {
  liveThreads--;
  ch.done = true;
  ch.running = false;

  // The runtime gives the number to a new thread as soon as the tid word is
  // clear, which can be earlier.
  if (findThread(ch.id) == &ch) {
    channels.erase(ch.id);
    setRecord(ch.id, -1);
    handler->threadGone(ch.id);
  }

  freeRecords.push_back(ch.record);
  ch.stateCv.notify_all();
  threadEndCv.notify_all();
}

// The thread asks the loader after a futex wait when it is held or has
// registers of thread_set_state to take.
void NativeCpu::setStop(Channel &ch) {
  __atomic_store_n(&record(ch)->stop,
                   ch.held() || !ch.newState.empty() ? 1u : 0u,
                   __ATOMIC_SEQ_CST);
}

// The thread is held: wait until it runs no code of the program. It has stopped
// when the loader has its message, or when it waits in a futex call of the
// helper, after which it sees Shared::stop. Elsewhere SIGALRM stops it; the
// helper drops a signal that comes while it returns to the program, so the
// signal is repeated. False: the thread has ended.
bool NativeCpu::waitStopped(Channel &ch) {
  Shared *s = record(ch);
  ch.stopWaiters++;

  while (!ended && !ch.done && ch.held() && ch.running &&
         !__atomic_load_n(&s->waiting, __ATOMIC_SEQ_CST)) {
    int tid = (int)__atomic_load_n(&s->tid, __ATOMIC_ACQUIRE);

    if (tid && pid > 0 && helperRuns())
      syscall(SYS_tgkill, pid, tid, SIGALRM);

    ch.stateCv.wait_for(*currentLock, std::chrono::milliseconds(1));
  }

  ch.stopWaiters--;
  return !ch.done;
}

// Deletes the channels of the threads that have ended and that no other thread
// uses any more.
void NativeCpu::dropEnded() {
  threadChannels.erase(
      std::remove_if(threadChannels.begin(), threadChannels.end(),
                     [](const std::unique_ptr<Channel> &w) {
                       return w->served && !w->stopWaiters && !w->inspected;
                     }),
      threadChannels.end());
}

// The current thread has stopped (the loader has its message of KIND): keep it
// while it is held, then give it the registers of thread_set_state.
void NativeCpu::park(Channel &ch, uint64_t kind,
                     std::unique_lock<std::mutex> &l) {
  joinState(ch, kind);
  const double deadline = limitOf(ch);

  if (ch.held()) {
    // other threads must see the mappings that its call changed
    sendBlock(ch, false);
  }

  while (ch.held() && !ended) {
    if (!deadline) {
      ch.stateCv.wait(l);
      continue;
    }

    double left = deadline - nowS();

    if (left <= 0) {
      timedOut = true;
      endProgram(nullptr);
      return;
    }

    ch.stateCv.wait_for(l, std::chrono::duration<double>(left));
  }

  if (!ch.newState.empty()) {
    changeState(ch.regs, ch.newState);
    ch.newState.clear();
    setStop(ch);
  }
}

int NativeCpu::suspendThread(uint64_t id) {
  Channel *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  ch->suspended++;
  setStop(*ch);

  if (ch == currentChannel)
    return darwin::MACH_SUCCESS; // serve() keeps the answer to this call

  return waitStopped(*ch) ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

int NativeCpu::resumeThread(uint64_t id) {
  Channel *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  if (!ch->suspended)
    return darwin::MACH_FAILURE;

  ch->suspended--;
  setStop(*ch);
  ch->stateCv.notify_all();
  return darwin::MACH_SUCCESS;
}

int NativeCpu::accessThread(uint64_t id, std::vector<uint64_t> &state,
                            bool write) {
  Channel *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  if (ch == currentChannel) {
    if (write)
      setThreadState(state);
    else
      state = threadState();

    return darwin::MACH_SUCCESS;
  }

  // As xnu, hold a thread that is not suspended meanwhile.
  ch->inspected++;
  setStop(*ch);
  bool alive = waitStopped(*ch);

  if (alive && !ended) {
    std::vector<uint64_t> regs(slots->nregs);

    // in a futex wait of the helper; the thread that serves it may write
    // ch->regs right now
    if (ch->running)
      loadBlock(regs, reinterpret_cast<uint8_t *>(record(*ch) + 1));
    else
      regs = ch->own.empty() ? ch->regs : ch->own;

    // the loader may still work on a call of the thread, so the thread takes
    // them when it goes on
    if (write)
      ch->newState = state;
    else
      state = ch->newState.empty() ? stateOf(regs) : ch->newState;
  }

  ch->inspected--;

  if (alive) {
    setStop(*ch);
    ch->stateCv.notify_all();
  }

  return alive ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

void NativeCpu::serve(Channel &ch, std::unique_lock<std::mutex> &l) {
  struct Reset { // L is gone when the function returns
    ~Reset() { currentLock = nullptr; }
  } reset;

  currentChannel = &ch;
  currentLock = &l;

  for (;;) {
    uint64_t kind = 0;
    const double deadline = limitOf(ch);

    if (l.owns_lock())
      l.unlock();

    RecvResult rr = recvBlock(ch, deadline, kind, true);
    takeLock(l);

    if (ended)
      return;

    ch.running = false;

    if (ch.held())
      ch.stateCv.notify_all();

    if (rr == TIMED_OUT) {
      timedOut = true;
      endProgram(nullptr);
      return;
    }

    if (rr == HELPER_ENDED) {
      if (!ch.started) { // the helper could not start the thread
        threadEnded(ch);
        return;
      }

      endProgram(std::make_exception_ptr(helperFailure()));
      return;
    }

    ch.started = true;

    // another thread of the parent of a vfork may have mapped the address
    if (kind == TRAP_FAULT && syncMemory()) {
      answer(ch, l);
      continue;
    }

    if (kind == TRAP_THREAD_EXIT) {
      close(ch.sock);
      ch.sock = -1;
      threadEnded(ch);
      return;
    }

    try {
      if (kind == TRAP_FAULT && fixFault(ch)) {
        answer(ch, l);
        continue;
      }

      if (kind == TRAP_SYSCALL)
        trapped();

      if (!ended) {
        // before a signal is delivered: that waits for the end of the
        // suspension
        park(ch, kind, l);
      }

      if (ended)
        return;

      if (kind == TRAP_FAULT) {
        Fault f = faultOf(ch);

        if (!handler->trapFault(f))
          throw Fail(f.code, handler->faultMessage(f), f.sig);
      } else if (kind == TRAP_SLICE_END) {
        // the loader interrupted the thread for a signal
        handler->trapPoint(false);
      } else if (kind == TRAP_SYSCALL) {
        handler->trapPoint(true);
      }
    } catch (...) {
      endProgram(std::current_exception());
      return;
    }

    if (ended)
      return;

    // Only the thread itself changes its mask, in a system call or when it
    // takes a signal, so this is the one place where the copy of the mask has
    // to follow.
    record(ch)->mask = handler->signalMask();
    answer(ch, l);
  }
}

void NativeCpu::runThreads(uint64_t start, uint64_t timeoutUs) {
  limit = timeoutUs ? nowS() + timeoutUs * 1e-6 : 0;
  std::unique_lock<std::mutex> l(lock);
  started = true;
  mainChannel.started = true; // an end of the channel is the end of the helper

  if (pid == -1)
    launch();

  mainChannel.regs[slots->pc] = start & wordMask;
  pushName();

  const size_t sharedBytes = (size_t)SHARED_COUNT * SHARED_SIZE;
  int fd;
  {
    LoaderFdLimit raised;
    fd = loaderFd(memfd_create("macho-run-threads", MFD_CLOEXEC));
  }
  void *p = fd >= 0 && ftruncate(fd, (off_t)sharedBytes) == 0
                ? mmap(nullptr, sharedBytes, PROT_READ | PROT_WRITE, MAP_SHARED,
                       fd, 0)
                : MAP_FAILED;

  if (p == MAP_FAILED)
    throw Fail(EXIT_INTERNAL, "cannot create the memory for the threads");

  shared = static_cast<uint8_t *>(p);
  setRecord(mainChannel.id, mainChannel.record);
  *lastSignal() = 1;
  setProgramPid();
  record(mainChannel)->mask = handler->signalMask();
  ops.push_back({REAL_THREADS, (uint64_t)programWordSize, libStart, libSize, fd,
                 true, nullptr, false});
  sendBlock(mainChannel);
  serve(mainChannel, l);
  finish(mainChannel, l);
  abort(); // the primary thread does not return from finish
}

// The primary thread of the program has ended: wait for the others.
void NativeCpu::awaitEnd(std::unique_lock<std::mutex> &l) {
  while (!ended && liveThreads > 0) {
    if (limit) {
      double left = limit - nowS();

      if (left <= 0) {
        timedOut = true;
        endProgram(nullptr);
        return;
      }

      threadEndCv.wait_for(l, std::chrono::duration<double>(left));
    } else {
      threadEndCv.wait(l);
    }
  }
}

// How the program ended.
int NativeCpu::threadsResult() const {
  if (error)
    std::rethrow_exception(error);

  if (timedOut)
    return TIME_LIMIT;

  return exited ? PROGRAM_EXIT : ALL_THREADS_ENDED;
}

// After serve(). The thread that ended the program ends the process as well. It
// keeps the lock until then, so no other thread of the loader goes on, and it
// waits for none of them: they may be in host calls that never return.
void NativeCpu::finish(Channel &ch, std::unique_lock<std::mutex> &l) {
  if (!ended) {
    if (&ch != primary)
      return; // only this thread has ended

    awaitEnd(l);
  }

  currentLock = &l; // for shutdown()
  handler->endProcess([this] { return threadsResult(); });
}

// Whether the helper has room for the channel of one more thread. The threads
// also receive descriptors of mappings, most of them one at a time, and the
// helper cannot go on without one of these.
bool NativeCpu::helperHasRoom() const {
  const rlim_t threads = (rlim_t)liveThreads + 1, others = 8;
  rlimit rl;

  return getrlimit(RLIMIT_NOFILE, &rl) != 0 ||
         threads + std::min<rlim_t>(threads, 32) + others <= rl.rlim_max;
}

int NativeCpu::spawnThread(uint64_t pc, uint64_t sp, uint64_t a0, uint64_t a1,
                           uint64_t id) {
  int sv[2];

  LoaderFdLimit raised;

  if (!helperHasRoom() ||
      (freeRecords.empty() && usedRecords == SHARED_COUNT) ||
      socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
    return darwin::WOULD_BLOCK;
  }

  sv[0] = loaderFd(sv[0]);
  sv[1] = loaderFd(sv[1]);
  std::unique_ptr<Channel> ch(new Channel);
  ch->sock = sv[0];
  ch->id = id;
  ch->regs.assign(slots->nregs, 0);
  Channel *raw = ch.get();

  // The thread of the loader serves the channel; it ends with the thread or the
  // program. The lock is held: the thread has not looked at anything yet.
  try {
    startServer([this, raw] {
      std::unique_lock<std::mutex> l(lock); // serve starts with the lock held
      serve(*raw, l);
      finish(*raw, l);
      raw->served = true;
      dropEnded();
    });
  } catch (const std::system_error &) {
    close(sv[0]);
    close(sv[1]);
    return darwin::WOULD_BLOCK;
  }

  if (freeRecords.empty()) {
    ch->record = usedRecords++;
  } else {
    ch->record = freeRecords.back();
    freeRecords.pop_back();
  }

  *record(*ch) = Shared();
  record(*ch)->mask = record(channel())->mask;
  setRecord(id, ch->record);
  ch->running = true; // it runs when the helper has the request
  channels[id] = raw;
  ops.push_back({SPAWN, pc, sp, 0, sv[1], true, nullptr, false});
  ops.push_back(
      {SPAWN_ARGS, a0, a1, (uint64_t)raw->record, -1, false, nullptr, false});
  threadChannels.push_back(std::move(ch));
  liveThreads++;
  return 0;
}
} // namespace native
#endif
