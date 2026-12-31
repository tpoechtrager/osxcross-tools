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

#ifndef OSXCROSS_MACHO_RUN_SIGNALS_SIGNALS_H
#define OSXCROSS_MACHO_RUN_SIGNALS_SIGNALS_H

// Signals of the guest. The loader plays the kernel: it keeps the actions, the
// masks and alternate stacks of the threads, the pending signals and the timer
// of setitimer(ITIMER_REAL), and it delivers a signal by writing a frame
// (Darwin's siginfo_t, ucontext_t and mcontext) on the guest stack and starting
// the trampoline of the runtime (mrun_sigtramp), which calls the handler and
// then sigreturn. Signal numbers, flags and layouts are Darwin's.

#include <atomic>
#include <csignal>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <pthread.h>
#include <set>
#include <thread>
#include <vector>
#include "cpu/cpu.h"

class Machine;

class Signals {
public:
  explicit Signals(Machine &m);
  ~Signals();
  Signals(const Signals &) = delete;
  Signals &operator=(const Signals &) = delete;

  // fork() of this process. The child has no timer thread to unlock a mutex
  // that it held. The timer thread takes every other lock of the loader only
  // while it holds tmu. A signal for the child waits until forkChild has run.
  pid_t fork();

  static bool isCall(uint64_t num);
  void syscall(uint64_t num);

  // A fault of the CPU in the current thread: true when a handler of the guest
  // takes it (the registers are those of the handler now), false when the
  // caller ends the program as before.
  bool fault(const Fault &f);

  // A fault noticed inside a hook of the CPU, where the registers cannot
  // change: the run stops, and runLoopPoint delivers it.
  void faultLater(const Fault &f);

  // Unicorn and green threads, between two runs of the CPU: a sigreturn, a
  // fault of faultLater and the pending signals of the current thread,
  // BEFORE_SWITCH before the scheduler picks the next thread. Returns true when
  // the run was stopped for a signal (the loop goes on even if the scheduler
  // would end it). Throws Fail for a fault without a handler.
  bool runLoopPoint(bool beforeSwitch);

  // Real threads: after a system call or an interruption of the current thread,
  // before it continues.
  void threadPoint(bool afterCall);

  // After a system call under Unicorn or with green threads: stops the run when
  // a signal is to be taken now.
  void afterCall();

  // Before THREAD_CREATE (R0 is its argument).
  void threadCall(uint64_t num, uint64_t r0);

  // Thread ID has ended: forget its mask, its pending signals and its frames.
  void threadGone(uint64_t id);

  // The current thread wrote to a pipe or socket without a reader: SIGPIPE.
  void sigpipe();

  // A signal from the host (handler of the loader: only atomics and a write).
  void hostArrived(int sig, const siginfo_t *si);

  // An EVFILT_SIGNAL knote counts signal SIG: it must arrive from the host even
  // when the program ignores it.
  void watchSignal(int sig);

  // Blocking calls that a signal of the guest interrupts. A loader thread waits
  // in such a host call between hostCallBegin and hostCallEnd; the timer thread
  // then interrupts it with a host signal of its own whenever it interrupts the
  // CPU. After the host call failed with EINTR, interruptCall says whether the
  // calling guest thread has a signal to take: then it returns the guest call's
  // result (-EINTR, or -MRUN_NET_RETRY to repeat the call after the handler
  // when the call is RESTARTABLE and the handler has SA_RESTART, as Darwin
  // restarts it) and the signal is delivered before the call returns. 0: the
  // host call is to be repeated.
  void hostCallBegin();
  void hostCallEnd();
  // Of the calling thread: a host signal arrived during the last host call.
  bool callInterrupted() const;
  int64_t interruptCall(bool restartable);
  // Darwin ends a wait in read, write, accept, select and the socket calls when
  // another thread closes the descriptor or replaces it with dup2; Linux waits
  // on. A FdWait names the descriptors of the calling thread's host calls in
  // its scope. closing() makes those of FD end: they fail with EBADF, and
  // closed() says so. poll has none, it waits on.
  class FdWait {
  public:
    FdWait(Signals &signals, const int *fds, size_t n);
    FdWait(Signals &signals, int fd) : FdWait(signals, &one, 1) { one = fd; }
    ~FdWait();
    bool closed() const { return state != OPEN; }
    bool closedPipe() const { return state == PIPE; }

  private:
    friend class Signals;
    enum State { OPEN, OTHER, PIPE };
    Signals &signals;
    const int *fds;
    size_t n;
    int one = -1;
    std::atomic<State> state{OPEN};
  };

  // Before the descriptor FD is closed or replaced.
  void closing(int fd);
  // One of the descriptors that the current host call waits for is being
  // closed.
  bool descriptorClosed() const;
  // While ON, the timer thread interrupts the host calls every two
  // milliseconds, without a signal of the guest.
  void interruptWaits(bool on);

  // For the scheduler: whether thread ID has a signal that ends an
  // interruptible wait (mrun_fwait_sig). If so, the signal is delivered before
  // the wait returns.
  bool takesSignal(uint64_t id);

  // pselect: MASK is the mask of the current thread for one wait, as in
  // sigsuspend. A handler that runs before the call returns restores the old
  // one. Otherwise waitMaskEnd does.
  void waitMaskBegin(uint32_t mask);
  void waitMaskEnd();

  // For the scheduler: whether PC is where a system call that the program made
  // returns (see asyncOk).
  bool atUserCall(uint64_t pc);
  // The virtual time at which the timer fires next (0: off). fireTimer makes
  // the signal of a timer that is due pending.
  double nextTimer();
  void fireTimer();
  // Whether a signal can come from the host (a handler for a host signal is
  // installed).
  bool hostSignalsPossible();
  // Whether a signal from the host has arrived that no thread has looked at
  // yet.
  bool hostSignalArrived() const { return hostPending.load() != 0; }
  // Waits up to SECONDS of real time for a signal from the host (with SIGNALS)
  // or until OVER is true, which changes in the function of wakeWaitHost.
  void waitHost(double seconds, bool signals,
                const std::function<bool()> &over);
  void wakeWaitHost(const std::function<void()> &change);
  // The mask of the current thread.
  uint32_t mask() { return cur().mask; }
  // The calling thread of the loader starts to work for the current guest
  // thread (CallWorkers).
  void workerBegins() { masksChanged(); }

  // abort() without a handler of SIGABRT, or after it returned: the program
  // ends by SIGABRT.
  void abortProgram();

  // The guest asked for SA_NOCLDWAIT (or SIG_IGN) for SIGCHLD. With --native
  // the host never gets that flag: the loader reaps its helper itself, so
  // wait4 emulates it for the children of the program.
  bool noChildWait() const { return chldFlags & 32; }
  // Whether the loader inherited an ignored SIGABRT. It has no handler of its
  // own for it, so nothing else needs a sigaction of SIGABRT: glibc 2.41 and
  // newer block one while a posix_spawn of the process waits for a FIFO.
  bool hostIgnoresAbort() const { return abortIgnored; }
  // Takes the children that the handler has reaped out of those of the program.
  void dropReaped();

  // The host status of a child (wait4) with Darwin's signal numbers.
  static int darwinStatus(int hostStatus);
  // Ends the loader by the signal of a fault that no handler took, as the
  // default action of SIG does.
  void endByFault(int sig) { defaultAction(sig); }
  static int toHost(int sig);   // 0: no such signal on the host
  static int fromHost(int sig); // 0: no Darwin signal

private:
  enum { SIGNAL_COUNT = 32 };

  struct Action {
    uint64_t handler = 0; // 0 SIG_DFL, 1 SIG_IGN
    uint32_t mask = 0;
    uint32_t flags = 0;
  };

  struct Info {
    int code = 0, pid = 0, uid = 0, status = 0;
    uint64_t addr = 0, value = 0;
    // from the CPU: si_addr is the address of the fault, si_status 0
    bool fault = false;
    int access = 0; // of a fault, as Fault::access
  };

  struct Frame { // a delivered signal whose handler has not returned
    uint64_t uc;
    Cpu::Context ctx;
  };

  // where deliver writes the frame
  struct FramePlace {
    uint64_t top;            // of the stack that the frame goes below
    uint64_t info, uc, mc;   // siginfo_t, ucontext_t, mcontext
    bool wasOnAlt, switched; // to the alternate stack
  };

  struct Thread {
    uint32_t mask = 0, pending = 0;
    Info info[SIGNAL_COUNT];
    uint64_t altSp = 0, altSize = 0;
    uint32_t altFlags = 4; // SS_DISABLE
    std::vector<Frame> frames;
    uint64_t returnUc = 0; // a sigreturn to carry out
    // deliver now, even inside the C library (a signal of the thread itself)
    bool sync = false;
    bool hasSaved = false; // sigsuspend: the mask to restore after the handler
    uint32_t savedMask = 0;
    bool hasFault = false;
    Fault fault;
    // Cpu::signalNumber() before the last look at the signals from outside
    uint32_t seen = 0;
  };

  Machine &m;
  uint32_t startMask = 0; // inherited, for the first thread
  Action act[SIGNAL_COUNT];
  uint64_t tramp = 0; // mrun_sigtramp of the runtime
  uint32_t procPending = 0;
  // SA_NOCLDSTOP and SA_NOCLDWAIT of the process, from the sigaction of SIGCHLD
  uint32_t chldFlags = 0;
  bool abortIgnored = false;
  Info procInfo[SIGNAL_COUNT];
  std::map<uint64_t, Thread> threads;

  // Set from host signal handlers and the timer thread.
  std::atomic<uint32_t> hostPending{0};
  // the siginfo of the last signal from the host
  struct HostInfo {
    std::atomic<int> code{0}, pid{0}, uid{0}, status{0};
  } hostInfo[SIGNAL_COUNT];
  std::atomic<bool> stopped{false}; // a run was stopped for a signal
  // signals that every thread blocks (masksChanged)
  uint32_t heldBack = 0;
  // signals that a kqueue counts (watchSignal)
  uint32_t kqWatched = 0;

  // The timer of ITIMER_REAL (seconds of the virtual clock, 0: off) and the
  // thread that fires it and interrupts the CPU for signals from the host.
  std::mutex tmu;
  std::condition_variable tcv;
  double timerAt = 0, timerInterval = 0;
  // ITIMER_VIRTUAL and ITIMER_PROF: in seconds of the CPU time of the program
  // (cpuNow), 0: off.
  double cpuAt[2] = {0, 0}, cpuInterval[2] = {0, 0};
  clockid_t cpuClock = CLOCK_PROCESS_CPUTIME_ID;
  // the helper of --native, whose user time ITIMER_VIRTUAL counts; 0: the
  // loader
  int cpuPid = 0;
  int cpuStat = -1; // /proc/<cpuPid>/stat
  // threads with a signal to take: interrupted until they take it
  // (Cpu::kickThread)
  std::set<uint64_t> kickIds;
  // a new signal: interrupt the program at once
  std::atomic<bool> urgent{false};
  // signals that wait for a thread to leave the C library: not urgent
  std::atomic<uint32_t> refused{0};
  // a timer has fired since the last interruption
  bool fresh = false;
  // the last interruption, and when the next one for waiting signals is due
  double kickedAt = 0, repeatAt = 0;
  // until then the program runs without an interruption by the timer
  double runUntil = 0;
  bool waitsEnd = false; // interruptWaits
  bool quit = false;
  std::thread watcher;
  int wakeFd[2] = {-1, -1};

  Thread &cur();
  bool forkChild();
  uint64_t curId();
  double now();
  void useCpuTime(int pid);
  double cpuNow(bool userOnly);
  void startWatcher();
  void watch();
  void wake();
  void interrupted(bool refusal);
  void timerFired(int sig);
  void setHostAction(int sig);
  void masksChanged();
  void collectHost();
  bool discarded(int sig);
  void raiseProc(int sig, const Info &i);
  void raiseThread(Thread &t, int sig, const Info &i);
  bool deliverPending(Thread &t, bool async, uint64_t pc, bool interruption);
  bool deliver(Thread &t, int sig, const Info &i);
  FramePlace placeFrame(const Thread &t, uint32_t flags);
  void signalInfo(int sig, const Info &i, std::vector<uint8_t> &bi);
  void userContext(const Thread &t, const FramePlace &at, uint32_t saved,
                   std::vector<uint8_t> &bu);
  void machineContext(int sig, const Info &i, const std::vector<uint64_t> &st,
                      std::vector<uint8_t> &bm);
  void defaultAction(int sig);
  void sigreturn(Thread &t);
  bool inLibc(uint64_t pc);
  bool asyncOk(uint64_t pc);
  bool afterStubCall(uint64_t pc, uint64_t &num);
  uint64_t returnAddress();
  void checkOthers();
  void settle(Thread &t);
  void sysSigaction(uint64_t signal, uint64_t action, uint64_t oldAction);
  void sysSigprocmask(Thread &t, uint64_t how, uint64_t set, uint64_t oldSet);
  void sysSigpending(Thread &t, uint64_t set);
  void sysKill(Thread &t, uint64_t process, uint64_t signal);
  void sysPthreadKill(Thread &t, uint64_t thread, uint64_t signal);
  void sysSigaltstack(Thread &t, uint64_t stack, uint64_t oldStack);
  void sysItimer(Thread &t, uint64_t num, uint64_t which, uint64_t arg1,
                 uint64_t arg2);
  void sysSigsuspend(Thread &t, uint32_t mask);
  int interruptingSignal(Thread &t);
  void interruptHostCalls();
  bool fireTimerLocked();

  // The loader threads that wait in an interruptible host call (hostCallBegin).
  std::mutex wmu;
  std::vector<std::pair<pthread_t, FdWait *>> hostWaiters;
  std::vector<FdWait *> fdWaits; // under wmu
  // a handler or the timer exists: host calls must be interruptible
  std::atomic<bool> interruptible{false};
  void sysSigwait(Thread &t, uint32_t set);
  // Whether a signal of SET that another process sends can end a wait, though
  // no handler and no timer exist. Without one, and without them, nothing ends
  // a sigsuspend or sigwait of the only thread.
  bool canArrive(uint32_t set);
};

#endif // OSXCROSS_MACHO_RUN_SIGNALS_SIGNALS_H
