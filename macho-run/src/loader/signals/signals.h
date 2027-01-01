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

// The signals of the program. The loader plays the kernel; signal numbers,
// flags and layouts are Darwin's. See docs/development/loader/signals.md.
//
// The life of a signal:
//   arrives  from a fault, a call of the program, a timer or the host
//   pending  in procPending or Thread::pending (hostPending first, from a host
//            handler or a timer)
//   picked   by a thread that does not block it, where the C library allows it
//   frame    siginfo_t, ucontext_t and mcontext on the thread's stack
//   handler  mrun_sigtramp of the runtime calls it
//   return   sigreturn restores the registers and the mask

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

// The actions, the masks and alternate stacks of the threads, the pending
// signals and the interval timers, and the delivery of a signal to its handler.
// Owned by Machine. It is used under the lock of the loader, by the timer
// thread of its own (tmu) and by handlers of the host (atomics); the members
// say which.
class Signals {
public:
  explicit Signals(Machine &m);
  ~Signals();
  Signals(const Signals &) = delete;
  Signals &operator=(const Signals &) = delete;

  // fork() of this process. The child has no timer thread to unlock a mutex
  // that it held. The timer thread takes every other lock of the loader only
  // while it holds tmu. The child returns with all signals of the host blocked
  // and without a timer thread, until childReady().
  pid_t fork();

  // In the child of fork(), once the CPU has what is the child's own: the
  // signals come again and the timer thread starts. Before that, the CPU and
  // the terminal code can still name the helper of the parent.
  void childReady();

  // Whether NUM is a system call of this class; syscall carries it out.
  static bool isCall(uint64_t num);
  void syscall(uint64_t num);

  // A fault of the CPU in the current thread: true when a handler of the
  // program takes it (the registers are those of the handler now), false when
  // the caller ends the program as before.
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

  // Only the sigreturn of runLoopPoint, for a stop of the debugger between the
  // two: it shows the registers that the program goes on with.
  void completeReturn();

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

  // A signal from the host, called by the loader's handler. Async-signal-safe:
  // atomics, Kqueues::noteSignal and a write to wakeFd.
  void hostArrived(int sig, const siginfo_t *si);

  // An EVFILT_SIGNAL knote counts signal SIG: it must arrive from the host even
  // when the program ignores it.
  void watchSignal(int sig);

  // Blocking calls that a signal of the program interrupts. A loader thread
  // waits in such a host call between hostCallBegin and hostCallEnd; the timer
  // thread then interrupts it with a host signal of its own whenever it
  // interrupts the CPU. After the host call failed with EINTR, interruptCall
  // says whether the calling thread of the program has a signal to take: then
  // it returns the call's result (-EINTR, or -MRUN_NET_RETRY to repeat the call
  // after the handler when the call is RESTARTABLE and the handler has
  // SA_RESTART, as Darwin restarts it) and the signal is delivered before the
  // call returns. 0: the host call is to be repeated. hostCallBegin and
  // hostCallEnd do not need the lock of the loader.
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
  // milliseconds, without a signal of the program.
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
  double nextTimer(); // takes tmu
  void fireTimer();   // takes tmu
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
  // The calling thread of the loader starts to work for the current thread of
  // the program (CallWorkers).
  void workerBegins() { masksChanged(); }

  // abort() without a handler of SIGABRT, or after it returned: the program
  // ends by SIGABRT.
  void abortProgram();

  // The program asked for SA_NOCLDWAIT (or SIG_IGN) for SIGCHLD. With --native
  // the host never gets that flag: the loader reaps its helper itself, so wait4
  // emulates it for the children of the program.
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
  // Async-signal-safe: they read a constant table.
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

  // Unless said otherwise, a member belongs to the lock of the loader: only the
  // thread of the loader that works for the program uses it. The timer thread
  // (watch) never takes that lock. Around fork(), and in the child, only one
  // thread touches them.
  Machine &m;
  uint32_t startMask = 0; // inherited, for the first thread
  Action act[SIGNAL_COUNT];
  uint64_t tramp = 0; // mrun_sigtramp of the runtime
  uint32_t procPending = 0;
  // SA_NOCLDSTOP and SA_NOCLDWAIT of the process, from the sigaction of SIGCHLD
  uint32_t chldFlags = 0;
  bool abortIgnored = false; // set by the constructor only
  Info procInfo[SIGNAL_COUNT];
  std::map<uint64_t, Thread> threads;

  // Atomics, set by handlers of the host and by the timer thread.
  std::atomic<uint32_t> hostPending{0};
  // the siginfo of the last signal from the host
  struct HostInfo {
    std::atomic<int> code{0}, pid{0}, uid{0}, status{0};
  } hostInfo[SIGNAL_COUNT];
  std::atomic<bool> stopped{false}; // a run was stopped for a signal
  // Under the lock of the loader again: signals that every thread blocks
  // (masksChanged)
  uint32_t heldBack = 0;
  // signals that a kqueue counts (watchSignal)
  uint32_t kqWatched = 0;

  // tmu protects the members from here to quit, except the atomics. The timer
  // thread takes the other locks of the loader only while it holds tmu.
  std::mutex tmu;
  std::condition_variable tcv;
  // The timer of ITIMER_REAL (seconds of the virtual clock, 0: off).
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
  // atomic: a new signal, interrupt the program at once
  std::atomic<bool> urgent{false};
  // atomic: signals that wait for a thread to leave the C library, not urgent
  std::atomic<uint32_t> refused{0};
  // a timer has fired since the last interruption
  bool fresh = false;
  // the last interruption, and when the next one for waiting signals is due
  double kickedAt = 0, repeatAt = 0;
  // until then the program runs without an interruption by the timer
  double runUntil = 0;
  bool waitsEnd = false; // interruptWaits
  bool quit = false;     // ends the timer thread

  std::thread watcher; // the timer thread; started by startWatcher
  // The pipe that wakes it. Opened by startWatcher before the thread starts;
  // the thread and the handlers of the host only read the numbers.
  int wakeFd[2] = {-1, -1};

  // The loader threads that wait in an interruptible host call (hostCallBegin)
  // and the FdWait in scope, both under wmu.
  std::mutex wmu;
  std::vector<std::pair<pthread_t, FdWait *>> hostWaiters;
  std::vector<FdWait *> fdWaits;
  // atomic: a handler or the timer exists, so host calls must be interruptible
  std::atomic<bool> interruptible{false};

  // --- Threads (signals.cpp) ---

  // The state of the current thread, made on its first use.
  Thread &cur();
  uint64_t curId();

  // --- Fork (fork.cpp) ---

  bool forkChild();
  // of the child between fork() and childReady()
  sigset_t childMask = {};
  bool childWatches = false; // the timer thread has to start again

  // --- Timers (timers.cpp) ---

  // Monotonic seconds plus the time that the virtual clock has jumped.
  double now();
  // ITIMER_VIRTUAL and ITIMER_PROF count the CPU time of process PID, 0: of the
  // loader. The caller holds tmu.
  void useCpuTime(int pid);
  double cpuNow(bool userOnly);
  void startWatcher();
  // The timer thread.
  void watch();
  // The timer thread interrupted a thread; REFUSAL: it could not take the
  // signal there. The caller holds tmu.
  void interrupted(bool refusal);
  // A timer of the loader fired for signal SIG. The caller holds tmu.
  void timerFired(int sig);
  // Fires ITIMER_REAL when it is due. The caller holds tmu.
  bool fireTimerLocked();

  // --- Host signals (host-signals.cpp) ---

  // Async-signal-safe: writes a byte to wakeFd.
  void wake();
  // Installs on the host what the action and the masks of the program for SIG
  // ask for.
  void setHostAction(int sig);
  // After a change of a mask.
  void masksChanged(sigset_t *later = nullptr);
  // Whether a signal of SET that another process sends can end a wait, though
  // no handler and no timer exist. Without one, and without them, nothing ends
  // a sigsuspend or sigwait of the only thread.
  bool canArrive(uint32_t set);

  // --- Delivery (delivery.cpp) ---

  // Moves hostPending into the pending signals of the process.
  void collectHost();
  void kickTakers(uint32_t signals);
  // Whether SIG is dropped when it is sent, because it is ignored.
  bool discarded(int sig);
  // Makes SIG pending, for the process or for thread T.
  void raiseProc(int sig, const Info &i);
  void raiseThread(Thread &t, int sig, const Info &i);
  // Delivers the pending signals that T does not block; true when a handler
  // got a frame. See the definition for ASYNC and INTERRUPTION.
  bool deliverPending(Thread &t, bool async, uint64_t pc, bool interruption);
  // What SIG does without a handler: nothing, a stop, or the end of the loader.
  void defaultAction(int sig);
  bool inLibc(uint64_t pc);
  // Whether a signal from outside may interrupt the thread at PC.
  bool asyncOk(uint64_t pc);
  // Whether PC is where a system call returns in its stub; NUM: its number.
  bool afterStubCall(uint64_t pc, uint64_t &num);
  // where the stub returns to
  uint64_t returnAddress();
  // Interrupts another thread that has a signal it could take.
  void checkOthers();
  // Stops the interruptions for threads that have no signal left to take.
  void settle(Thread &t);

  // --- Frames (frames.cpp) ---

  // Writes the frame of SIG and sets the registers for the handler. Returns
  // true; throws Fail when the frame cannot be written.
  bool deliver(Thread &t, int sig, const Info &i);
  FramePlace placeFrame(const Thread &t, uint32_t flags);
  // The bytes of siginfo_t, ucontext_t (SAVED: uc_sigmask) and the mcontext.
  void signalInfo(int sig, const Info &i, std::vector<uint8_t> &bi);
  void userContext(const Thread &t, const FramePlace &at, uint32_t saved,
                   std::vector<uint8_t> &bu);
  void machineContext(int sig, const Info &i, const std::vector<uint64_t> &st,
                      std::vector<uint8_t> &bm);
  // Restores the registers and the mask from the frame at Thread::returnUc.
  void sigreturn(Thread &t);

  // --- Waiting (waiting.cpp) ---

  // The first signal that T takes now and that ends a waiting call, 0: none.
  int interruptingSignal(Thread &t);
  // Sends the host signal that ends host calls to every waiter.
  void interruptHostCalls();
  void sysSigsuspend(Thread &t, uint32_t mask);
  void sysSigwait(Thread &t, uint32_t set);

  // --- System calls (signal-calls.cpp) ---

  // Each sets the result of the call, see syscall for the arguments.
  void sysSigaction(uint64_t signal, uint64_t action, uint64_t oldAction);
  void sysSigprocmask(Thread &t, uint64_t how, uint64_t set, uint64_t oldSet);
  void sysSigpending(Thread &t, uint64_t set);
  void sysKill(Thread &t, uint64_t process, uint64_t signal);
  void sysPthreadKill(Thread &t, uint64_t thread, uint64_t signal);
  void sysSigaltstack(Thread &t, uint64_t stack, uint64_t oldStack);
  // setitimer and getitimer, NUM: which of the two
  void sysItimer(Thread &t, uint64_t num, uint64_t which, uint64_t arg1,
                 uint64_t arg2);
};

#endif // OSXCROSS_MACHO_RUN_SIGNALS_SIGNALS_H
