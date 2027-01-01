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

// Real threads: every guest thread is a host thread with a Jit of its own. It
// runs translated code until the program makes a system call, faults or is
// interrupted, and does the work of the loader itself, with the lock of the
// loader. The rules are those of the native mode (cpu/native/threads.cpp).
#include "dynarmic.h"
#include "guest/call-numbers.h"
#include "guest/darwin-errors.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <emmintrin.h>
#include <linux/futex.h>
#include <sched.h>
#include <sys/syscall.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace dynarmic {

const HaltReason Interruption = HaltReason::UserDefined2;

static double nowS() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// The signal of the host that ends a wait in mrun_fwait_sig. Its handler only
// notes that the signal has arrived.
static int wakeSignal() { return SIGRTMIN + 7; }

static void blockWakeSignal(bool on) {
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, wakeSignal());
  pthread_sigmask(on ? SIG_BLOCK : SIG_UNBLOCK, &s, nullptr);
}

static void startHostThread(std::function<void()> body) {
  std::unique_ptr<std::function<void()>> arg(
      new std::function<void()>(std::move(body)));
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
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

// Takes the lock of the loader. Most calls hold it for about a microsecond:
// look at it for a while before sleeping.
static void acquire(std::unique_lock<std::mutex> &l) {
  static const bool Alone = std::thread::hardware_concurrency() < 2;

  for (int i = 0; i < 200 && !Alone; i++) {
    if (l.try_lock())
      return;

    for (int k = 0; k < 20; k++)
      _mm_pause();
  }

  l.lock();
}

// ---- Interruptions ----

// Before the thread runs code of the program. The timer thread can interrupt it
// from now on.
void DynarmicCpu::addKickable(Thread &t) {
  std::lock_guard<std::mutex> l(kickMu);
  t.host = pthread_self();
  kickable[t.id] = &t;
}

void DynarmicCpu::removeKickable(Thread &t) {
  std::lock_guard<std::mutex> l(kickMu);
  auto it = kickable.find(t.id);

  if (it != kickable.end() && it->second == &t)
    kickable.erase(it);
}

// The caller holds kickMu.
void DynarmicCpu::interruptThread(Thread &t) {
  t.jit().HaltExecution(Interruption);

  // Other waits keep the signal blocked, and every one that is sent stays
  // queued on the host: send one at a time.
  if (t.bySignal && !t.wakeSent.exchange(true) &&
      pthread_kill(t.host, wakeSignal()) != 0) {
    t.wakeSent = false;
  }
}

void DynarmicCpu::kick() {
  if (!real) {
    kicked = true;
    return;
  }

  std::lock_guard<std::mutex> l(kickMu);

  for (auto &kv : kickable)
    interruptThread(*kv.second);
}

void DynarmicCpu::kickThread(uint64_t id) {
  if (!real) {
    kick();
    return;
  }

  std::lock_guard<std::mutex> l(kickMu);
  auto it = kickable.find(id);

  if (it != kickable.end())
    interruptThread(*it->second);
}

void DynarmicCpu::forkLock(bool on) {
  if (on)
    kickMu.lock();
  else
    kickMu.unlock();
}

// The other threads can no longer be interrupted: the watcher of the child must
// not find them.
void DynarmicCpu::forkedChild() {
  if (real) {
    std::lock_guard<std::mutex> l(kickMu);
    kickable.clear();
    kickable[tc->id] = tc;
  }
}

// From the timer thread: every thread reports the next interruption, wherever
// it is.
void DynarmicCpu::newSignal() {
  if (!++lastSignal)
    ++lastSignal;
}

void DynarmicCpu::holdSignal(uint64_t id, uint32_t number) {
  if (Thread *t = real ? findThread(id) : nullptr)
    t->held = number;
}

// The thread was interrupted for a signal that it could not take in the C
// library, and it is still there: the loader tries again soon.
bool DynarmicCpu::leaveAlone(Thread &t) {
  const uint32_t held = t.held;
  const uint64_t pc = t.jit().GetPC();
  return held && held == lastSignal && !t.stopped && pc - libStart < libSize &&
         pc != t.waited;
}

// ---- Running ----

// Waits while the word at ADDR is VALUE, for at most US microseconds, or
// without a limit if US is ~0. The result of the system call, or the negative
// errno. Not a private futex: another process can have the page.
long DynarmicCpu::futexWait(uint64_t addr, uint32_t value, uint64_t us) {
  timespec ts = {(time_t)(us / 1000000), (long)(us % 1000000 * 1000)};
  const long k = syscall(SYS_futex, base + addr, FUTEX_WAIT, value,
                         us == ~0ull ? nullptr : &ts, nullptr, 0);
  return k < 0 ? -errno : k;
}

// The system calls that do not need the loader. Stop::None: the thread goes on.
DynarmicCpu::Stop DynarmicCpu::localCall(Thread &t) {
  A64::Jit &jit = t.jit();
  // arm64_32: the upper half of an argument register is undefined.
  auto arg = [&](size_t n) -> uint64_t {
    return ilp32 ? (uint32_t)jit.GetRegister(n) : jit.GetRegister(n);
  };
  const uint64_t number = jit.GetRegister(16), a0 = arg(0), a1 = arg(1);

  t.waited = number == guest::Call::THREAD_WAIT ||
                     number == guest::Call::THREAD_WAIT_SIGNAL ||
                     number == guest::Call::WAIT
                 ? jit.GetPC()
                 : 0;

  switch (number) {
  // mrun_fwait(address, value, microseconds or -1): 0 woken, 1 timeout, 2 other
  // value
  case guest::Call::THREAD_WAIT:
  // the same, and a signal ends it. The loader then says whether the program
  // has one.
  case guest::Call::THREAD_WAIT_SIGNAL: {
    if (a0 >= ArenaSize) {
      jit.SetRegister(0, 0);
      return Stop::NONE;
    }

    const bool bySignal = number == guest::Call::THREAD_WAIT_SIGNAL;
    // -1 means no time limit, also as a 32-bit number.
    const uint64_t us = ilp32 && arg(2) == 0xffffffff ? ~0ull : arg(2);
    long k;

    t.waiting = true;

    if (bySignal) {
      t.bySignal = true;
      // Most waits for a mutex end within microseconds: they do without the
      // calls for the signal mask.
      const uint64_t first = std::min<uint64_t>(us, 100);
      k = futexWait(a0, (uint32_t)a1, first);

      if (k == -ETIMEDOUT) {
        sigset_t pending;
        sigpending(&pending);
        const bool interrupted = sigismember(&pending, wakeSignal()) == 1;
        blockWakeSignal(false); // a pending one is delivered here

        if (interrupted)
          k = -EINTR;
        else if (us > first)
          k = futexWait(a0, (uint32_t)a1, us == ~0ull ? us : us - first);

        blockWakeSignal(true);
      }
    } else {
      k = futexWait(a0, (uint32_t)a1, us);
    }

    t.bySignal = false;
    t.waiting = false;

    if (bySignal && k == -EINTR)
      return Stop::CALL;

    // a bad address ends the wait as well
    const uint64_t result = k == -ETIMEDOUT ? 1 : k == -EAGAIN ? 2 : 0;

    if (t.stopped) { // another thread looks at the registers now
      t.result = result;
      t.hasResult = true;
      return Stop::HELD;
    }

    jit.SetRegister(0, result);
    return Stop::NONE;
  }

  // mrun_fwake(address, n or -1): the number woken
  case guest::Call::THREAD_WAKE: {
    const int64_t n = ilp32 ? (int32_t)a1 : (int64_t)a1;
    const long k = a0 >= ArenaSize
                       ? 0
                       : syscall(SYS_futex, base + a0, FUTEX_WAKE,
                                 n < 0 || n > 0x7fffffff ? 0x7fffffff : (int)n,
                                 nullptr, nullptr, 0);
    jit.SetRegister(0, k < 0 ? 0 : (uint64_t)k);
    return Stop::NONE;
  }

  case guest::Call::THREAD_YIELD:
    sched_yield();
    return Stop::NONE;

  // mrun_clock(kind): nanoseconds of the Linux clock KIND
  case guest::Call::CLOCK: {
    timespec ts;
    const bool ok = a0 < 4 && clock_gettime((clockid_t)a0, &ts) == 0;
    jit.SetRegister(
        0, ok ? (uint64_t)ts.tv_sec * 1000000000 + (uint64_t)ts.tv_nsec : 0);
    return Stop::NONE;
  }

  case guest::Call::THREAD_EXIT:
    return Stop::EXITED;
  }

  return Stop::CALL;
}

// Runs code of the program until the loader is needed, without the lock.
DynarmicCpu::Stop DynarmicCpu::go(Thread &t) {
  A64::Jit &jit = t.jit();

  for (;;) {
    t.trap = Stop::NONE;
    const HaltReason why = jit.Run();

    if (t.fault)
      return Stop::FAULTED;

    if (t.trap == Stop::CALL) {
      const Stop s = localCall(t);

      if (s != Stop::NONE)
        return s;
    } else if (t.trap != Stop::NONE) {
      return t.trap;
    }

    if (Dynarmic::Has(why, CodeFull))
      return Stop::CACHE_FULL;

    if (Dynarmic::Has(why, Interruption) && !leaveAlone(t))
      return Stop::INTERRUPTED;
  }
}

// Runs the guest thread T until it or the program ends. Called and left with
// the lock.
void DynarmicCpu::serve(Thread &t, std::unique_lock<std::mutex> &l) {
  tc = &t;
  tlk = &l;
  blockWakeSignal(true);
  addKickable(t);

  while (!ended) {
    t.running = true;
    l.unlock();
    const Stop why = go(t);
    acquire(l);

    if (ended)
      break;

    t.running = false;

    if (t.isHeld())
      t.cv.notify_all();

    if (why == Stop::EXITED) {
      threadEnded(t);
      break;
    }

    try {
      if (why == Stop::CALL)
        handler->interrupt(2);
      else if (why == Stop::CACHE_FULL)
        resetCode();

      if (!ended) {
        // before a signal is delivered: that waits for the end of the
        // suspension
        park(t, l);
      }

      if (ended)
        break;

      if (why == Stop::FAULTED) {
        Fault f = *t.fault;
        t.fault.reset();
        firstOfPair(f);
        handler->threadFault(f);
      } else if (why == Stop::UNDEFINED || why == Stop::BREAKPOINT) {
        // the exception numbers of Machine::interrupt
        handler->interrupt(why == Stop::BREAKPOINT ? 7 : 1);
        handler->trapPoint(false);
      } else {
        handler->trapPoint(why == Stop::CALL);
      }
    } catch (...) {
      endProgram(std::current_exception());
    }
  }

  removeKickable(t);
  tlk = nullptr; // L is gone when the caller returns
}

void DynarmicCpu::hostWait(bool begin) {
  if (!real || !tlk)
    return;

  if (begin)
    tlk->unlock();
  else
    acquire(*tlk);
}

// The space for translations is nearly full. Without a thread that runs one,
// all can be dropped.
void DynarmicCpu::resetCode() {
  std::vector<Thread *> held;

  if (A64::Jit::SpaceRemaining(*code) < 2 * CodeReserve && holdOthers(held)) {
    A64::Jit::ResetCode(*code);
    resets++;

    if (cache)
      cache->dropped();
  }

  releaseOthers(held);
}

// ---- The end of threads and of the program ----

DynarmicCpu::Thread *DynarmicCpu::findThread(uint64_t id) {
  auto it = threads.find(id);
  return it == threads.end() ? nullptr : it->second;
}

// The program ends: E is the reason (null: it called exit, all its threads
// ended or the time is over). The caller holds the lock and keeps it: the other
// threads end with the process, at the latest when they need the loader.
void DynarmicCpu::endProgram(std::exception_ptr e) {
  if (!ended) {
    ended = true;

    if (e)
      error = e;
  }

  wakeAll();
}

void DynarmicCpu::wakeAll() {
  endCv.notify_all();

  for (auto &kv : threads)
    kv.second->cv.notify_all();
}

// mrun_texit(tid): the word at TID becomes 0, and the threads that wait for it
// wake up. The guest gives the number of the thread and its stack to a new
// thread from then on, so the loader has to forget the thread first.
void DynarmicCpu::threadEnded(Thread &t) {
  const uint64_t tid =
      ilp32 ? (uint32_t)t.jit().GetRegister(0) : t.jit().GetRegister(0);

  live--;
  t.done = true;
  removeKickable(t);
  threads.erase(t.id);
  handler->threadGone(t.id);
  t.cv.notify_all();
  endCv.notify_all();

  if (uint8_t *p = tid ? hostPtr(tid, 4, true) : nullptr) {
    __atomic_store_n((uint32_t *)p, 0, __ATOMIC_RELEASE);
    syscall(SYS_futex, p, FUTEX_WAKE, 0x7fffffff, nullptr, nullptr, 0);
  }
}

// Deletes the threads that have ended and that no other thread uses any more.
// Whoever gives up its use of a thread calls this.
void DynarmicCpu::dropEnded() {
  workers.erase(std::remove_if(workers.begin(), workers.end(),
                               [](const std::unique_ptr<Thread> &w) {
                                 return w->served && !w->waits && !w->inspected;
                               }),
                workers.end());
}

// MACHO_RUN_TEST_STATS=1: for the tests.
void DynarmicCpu::reportCounts() const {
  const char *on = getenv("MACHO_RUN_TEST_STATS");

  if (on && !strcmp(on, "1")) {
    const auto kept = std::count_if(
        workers.begin(), workers.end(),
        [](const std::unique_ptr<Thread> &w) { return w->served; });
    fprintf(stderr,
            "macho-run: ended threads kept: %zd, translations dropped: %u\n",
            (ssize_t)kept, resets);
  }
}

// How the program ended.
int DynarmicCpu::threadsResult() const {
  if (error)
    std::rethrow_exception(error);

  if (timedOut)
    return TIME_LIMIT;

  return exited ? PROGRAM_EXIT : ALL_THREADS_ENDED;
}

// After serve(). The thread that ended the program ends the process as well. It
// keeps the lock until then, so no other thread goes on in the loader, and it
// waits for none of them: they may be in host calls that never return.
void DynarmicCpu::finish(Thread &t, std::unique_lock<std::mutex> &l) {
  if (!ended) {
    if (&t != primary)
      return; // only this thread has ended

    while (!ended && live > 0)
      endCv.wait(l);
  }

  tlk = &l; // for shutdown()
  reportCounts();
  saveCode();
  handler->endProcess([this] { return threadsResult(); });
}

// A thread that ends the program when the time is over.
void DynarmicCpu::startLimit() {
  if (limit) {
    startHostThread([this] {
      double wait;

      while ((wait = limit - nowS()) > 0)
        std::this_thread::sleep_for(std::chrono::duration<double>(wait));

      std::unique_lock<std::mutex> l(lock);

      if (!ended) {
        timedOut = true;
        endProgram(nullptr);
      }

      tlk = &l;
      saveCode();
      handler->endProcess([this] { return threadsResult(); });
    });
  }
}

void DynarmicCpu::runThreads(uint64_t start, uint64_t timeoutUs) {
  limit = timeoutUs ? nowS() + (double)timeoutUs * 1e-6 : 0;

  struct sigaction sa = {};
  sa.sa_handler = [](int) {
    if (Thread *t = tc)
      t->wakeSent = false;
  };
  sigaction(wakeSignal(), &sa, nullptr);

  std::unique_lock<std::mutex> l(lock);
  threads[mainThread.id] = &mainThread;
  mainThread.jit().SetPC(start);
  startCache();
  startLimit();
  serve(mainThread, l);
  finish(mainThread, l);
  abort(); // the primary thread does not return from finish
}

int DynarmicCpu::spawnThread(uint64_t pc, uint64_t sp, uint64_t a0, uint64_t a1,
                             uint64_t id) {
  std::unique_ptr<Thread> t(new Thread(*this, id));
  Thread *raw = t.get();
  A64::Jit &jit = raw->jit();

  jit.SetPC(stripPointer(pc));
  jit.SetSP(sp);
  jit.SetRegister(0, a0);
  jit.SetRegister(1, a1);
  // As with green threads, a thread starts with the control registers of the
  // program's start.
  raw->running = true;

  try {
    startHostThread([this, raw] {
      std::unique_lock<std::mutex> l(lock);
      serve(*raw, l);
      finish(*raw, l);
      raw->served = true;
      dropEnded();
    });
  } catch (std::system_error &) {
    return darwin::WOULD_BLOCK;
  }

  // The lock is held: the thread has not looked at anything yet.
  threads[id] = raw;
  workers.push_back(std::move(t));
  live++;
  return 0;
}

void DynarmicCpu::shutdown() {
  if (!real)
    return;

  // From the exec call, the thread holds the lock already; from main() after an
  // error it does not.
  std::unique_lock<std::mutex> l(lock, std::defer_lock);

  if (!tlk || !tlk->owns_lock())
    l.lock();

  ended = true;
  saveCode();
  wakeAll();
}

// The threads end with the execve of the host, and only if it succeeds. The
// caller holds the lock.
bool DynarmicCpu::prepareExec() {
  saveCode();
  return true;
}

// ---- thread_suspend, and the registers of other threads ----

void DynarmicCpu::setStopped(Thread &t) {
  t.stopped = t.isHeld() || !t.newState.empty();
}

// The thread is held: wait until it runs no code of the program. It has stopped
// when it handles a call, or when it waits in localCall, after which it looks
// at Thread::stopped. False: the thread has ended.
bool DynarmicCpu::waitStopped(Thread &t) {
  t.waits++;

  while (!ended && !t.done && t.isHeld() && t.running && !t.waiting) {
    t.jit().HaltExecution(Interruption);
    t.cv.wait_for(*tlk, std::chrono::milliseconds(1));
  }

  t.waits--;
  return !t.done;
}

// The current thread has stopped: keep it while it is held, then give it the
// registers of thread_set_state.
void DynarmicCpu::park(Thread &t, std::unique_lock<std::mutex> &l) {
  while (t.isHeld() && !ended)
    t.cv.wait(l);

  if (t.hasResult) {
    t.jit().SetRegister(0, t.result);
    t.hasResult = false;
  }

  if (!t.newState.empty()) {
    changeState(t.jit(), t.newState);
    t.newState.clear();
    setStopped(t);
  }
}

int DynarmicCpu::suspendThread(uint64_t id) {
  Thread *t = findThread(id);

  if (!t)
    return darwin::MACH_INVALID_ARGUMENT;

  t->suspended++;
  setStopped(*t);

  if (t == tc)
    return darwin::MACH_SUCCESS; // serve() keeps the answer to this call

  const bool alive = waitStopped(*t);
  dropEnded(); // T may be gone now
  return alive ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

int DynarmicCpu::resumeThread(uint64_t id) {
  Thread *t = findThread(id);

  if (!t)
    return darwin::MACH_INVALID_ARGUMENT;

  if (!t->suspended)
    return darwin::MACH_FAILURE;

  t->suspended--;
  setStopped(*t);
  t->cv.notify_all();
  return darwin::MACH_SUCCESS;
}

int DynarmicCpu::accessThread(uint64_t id, std::vector<uint64_t> &state,
                              bool write) {
  Thread *t = findThread(id);

  if (!t)
    return darwin::MACH_INVALID_ARGUMENT;

  // The program sees lr without a signature, which stays unless the program
  // changes lr.
  auto access = [&] {
    std::vector<uint64_t> now =
        t->newState.empty() ? stateOf(t->jit()) : t->newState;

    if (!write) {
      state = now;
      state[LR] = stripPointer(state[LR]);
      return;
    }

    if (state.size() > LR && state[LR] == stripPointer(now[LR]))
      state[LR] = now[LR];

    if (t == tc) {
      changeState(t->jit(), state);
    } else {
      // the loader may still work on a call of the thread, which takes them
      // when it goes on
      t->newState = state;
    }
  };

  if (t == tc) {
    access();
    return darwin::MACH_SUCCESS;
  }

  // As xnu, hold a thread that is not suspended meanwhile.
  t->inspected++;
  setStopped(*t);
  const bool alive = waitStopped(*t);

  if (alive && !ended)
    access();

  t->inspected--;

  if (alive) {
    setStopped(*t);
    t->cv.notify_all();
  }

  dropEnded(); // T may be gone now
  return alive ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

// ---- fork ----

// Stops the other threads of the program, also those that start meanwhile. They
// are in the loader or wait in localCall then: none runs translated code or
// holds a lock of dynarmic. They stay so until releaseOthers. False: the
// program ends.
bool DynarmicCpu::holdOthers(std::vector<Thread *> &held) {
  for (bool again = true; again && !ended;) {
    again = false;

    for (auto &kv : threads) {
      Thread *t = kv.second;

      if (t == tc || std::find(held.begin(), held.end(), t) != held.end())
        continue;

      held.push_back(t);
      t->inspected++;
      setStopped(*t);
      // releases the lock: the list of the threads may have changed
      waitStopped(*t);
      again = true;
      break;
    }
  }

  return !ended;
}

void DynarmicCpu::releaseOthers(std::vector<Thread *> &held) {
  for (Thread *t : held) {
    t->inspected--;
    setStopped(*t);
    t->cv.notify_all();
  }

  held.clear();
  dropEnded();
}

pid_t DynarmicCpu::forkProcess(const std::function<pid_t()> &hostFork) {
  if (!real)
    return hostFork();

  std::vector<Thread *> held;

  if (!holdOthers(held)) {
    releaseOthers(held);
    errno = EAGAIN;
    return -1;
  }

  const pid_t pid = hostFork();
  const int e = errno;

  if (pid == 0)
    becomeChild(*tc);
  else
    releaseOthers(held);

  errno = e;
  return pid;
}

// The child has only the thread T. The memory of the program is a copy.
void DynarmicCpu::becomeChild(Thread &t) {
  // The other threads are never deleted: they waited on their condition
  // variables, and destroying one with a waiter blocks.
  for (auto &w : workers)
    if (w.get() != &t)
      w.release();

  workers.erase(std::remove(workers.begin(), workers.end(), nullptr),
                workers.end());
  threads.clear();
  threads[t.id] = &t;
  live = 1;
  primary = &t;
  t.suspended = t.inspected = t.waits = 0;
  t.stopped = false;
  t.held = 0;
  t.bySignal = false;
  t.wakeSent = false; // the child has no queued signals
  t.newState.clear();
  new (&t.cv) std::condition_variable;
  new (&endCv) std::condition_variable;

  if (memFd >= 0) { // it is the memory of the parent
    close(memFd);
    memFd = -1;
    openMemory();
  }

  if (cache)
    cache->forked();

  startLimit();
}

} // namespace dynarmic
