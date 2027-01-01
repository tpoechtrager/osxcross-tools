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

#ifndef OSXCROSS_MACHO_RUN_CORE_SCHEDULER_H
#define OSXCROSS_MACHO_RUN_CORE_SCHEDULER_H

// The thread scheduler. All threads of the program take turns on the one
// emulated CPU: a thread runs for a slice of instructions (Options::slice) or
// until it blocks, yields or ends. A thread is not preempted inside the part of
// the C library that is not reentrant (section __mrunlibc). When every thread
// waits, the virtual clock jumps to the earliest timeout, but not past the
// timer of setitimer, not while a child process runs and not while a thread
// waits for a word in shared memory or in the host (CallWorkers); when none has
// a timeout the program is deadlocked (exit 122). The scheduler only uses the
// architecture neutral interface of Cpu (register roles, contextSave and the
// like).

#include "guest/call-numbers.h"
#include <atomic>
#include <functional>
#include <map>
#include <vector>
#include "core/call-workers.h"
#include "cpu/cpu.h"

class Machine;

// Owned by Machine. It has no lock of its own: only the thread of the loader
// that runs the program or holds the turn (CallWorkers) uses it. With real
// threads the host schedules; the class then only starts threads, controls them
// (control) and names the current one, under the lock of the loader. All
// members, and the Threads, are used that way unless their comment says
// otherwise.
class Scheduler {
public:
  explicit Scheduler(Machine &m) : m(m) {}

  ~Scheduler();
  Scheduler(const Scheduler &) = delete;
  Scheduler &operator=(const Scheduler &) = delete;

  // Clears the exclusive monitor of ARM: before another thread gets the CPU,
  // and where a signal handler starts and returns.
  void clearMonitor();

  // Called once before the run: finds the part of the C library that is never
  // preempted (section __mrunlibc) and maps the clrex page. LIB_IMG is the
  // image of the C library (or of the static program).
  void setup(const Bytes &libImg);

  // Whether NUM is a call that syscall() handles.
  static bool isThreadCall(uint64_t num) {
    return (num >= guest::Call::THREAD_CREATE &&
            num <= guest::Call::THREAD_EXIT) ||
           num == guest::Call::THREAD_WAIT_SIGNAL;
  }

  // The child of a fork has only the thread that called it.
  void forkChild();

  // Suspend (op 0) and resume (1) the thread ID, and read (2) or write (3) its
  // registers, which are the words of Cpu::threadState at BUF (SIZE words at
  // most). The result is a Mach kern_return_t, or the number of words for op 2.
  void control(uint64_t op, uint64_t id, uint64_t buf, uint64_t size);

  // Handles the thread call NUM (isThreadCall) with its first two arguments. A
  // blocking call receives its result when the scheduler resumes the thread.
  void syscall(uint64_t num, uint64_t r0, uint64_t r1);

  bool multi() const { return order.size() > 1; } // more than one live thread

  void clearFlags() {
    switchAsked = rearm = deferred = handlerStarts = false;
  } // before each emu_start

  // The current thread goes on in a signal handler of the program. The slice
  // may end there, wherever the signal arrived: the handler can be preempted,
  // and a thread that raises one signal after another would never leave the
  // CPU.
  void handlerStarted() { handlerStarts = true; }

  // The system call of the current thread would block the others: the run ends,
  // and makeDeferredCall makes the call.
  void deferCall();
  void makeDeferredCall();

  // Whether the current thread waits in the host for the rest of its system
  // call.
  bool inHostCall() const { return cur->state == IN_HOST; }

  // After a run that ended without exit(): decide what runs next. Returns true
  // to go on, with START the address; false when the time or instruction limit
  // of a single thread ended the run (or every thread ended: then
  // Machine::exitStatus is 0).
  bool afterRun(uint64_t pc, uint64_t &start, bool &extend);
  std::string whereSuffix() const; // " (thread N)"

  // --- What others ask ---

  // the number of the running thread (1 for the main thread)
  uint64_t currentId() const;

  uint64_t libcStart() const { return libcLo; }

  uint64_t libcEnd() const { return libcHi; }

  // inside the part of the C library that is never preempted
  bool inLibc(uint64_t pc) const {
    pc &= ~1ull;
    return libcLo <= pc && pc < libcHi;
  }

  // Seconds that the virtual clock is ahead of the host's: all threads waited
  // for a timeout.
  double virtualSkew() const { return skew.load(); }

  // --- The debugger (debugger/gdb-stub.cpp) ---

  // A system call of the last run asks for a
  // thread switch or a new run.
  bool pendingSwitch() const { return switchAsked || rearm; }

  // the live threads, the main thread first
  std::vector<uint64_t> threadIds() const;

  // Run FN with the registers of thread ID in the CPU; what FN writes stays
  // with the thread. False: no such thread.
  bool withThread(uint64_t id, const std::function<void()> &fn);

  // Make the ready thread ID the current one (it runs next). False: no such
  // thread, or it waits.
  bool selectThread(uint64_t id);

private:
  enum State {
    READY,   // runs, or can run unless it is suspended
    BLOCKED, // waits in block(): for a wake, a timeout, a signal or a change of
             // a shared word
    IN_HOST, // a worker makes its system call; it can run again once the host
             // has answered
    DONE     // has ended; switchTo removes it
  };

  // A thread of the program, owned by order: from its creation until switchTo
  // leaves it after its end, or forkChild drops it.
  struct Thread {
    uint64_t id;
    uint64_t entry = 0, fn = 0, arg = 0, stack = 0, size = 0;
    // saved state; null while running or before the first run
    Cpu::Context ctx = nullptr;
    State state = READY;
    uint64_t key = 0; // address it waits on
    // the word at that address when the wait began
    uint32_t value = 0;
    // another process can change the word: nobody in this one tells the
    // scheduler
    bool shared = false;
    CallWorkers::Worker *worker = nullptr; // IN_HOST: it makes the system call
    bool hasDeadline = false;
    double deadline = 0; // virtual time of its timeout
    uint64_t seq = 0;    // order of blocking: the wakeup order
    // thread_suspend without thread_resume: it does not run
    unsigned suspended = 0;
    bool hasRet = false;
    // result of its blocking call (0 woken, 1 timeout, 3 a signal), set when it
    // continues
    int64_t ret = 0;
    // a signal of the program ends the wait (mrun_fwait_sig)
    bool sigWait = false;
    // registers of thread_set_state, written after the host call of the thread
    // had ended and before it got the result: they replace the result too
    std::vector<uint64_t> written;

    explicit Thread(uint64_t id) : id(id) {}
  };

  typedef std::unique_ptr<Thread> ThreadP;

  // What the waits of one round of pick() depend on, apart from a timeout.
  struct Waits {
    bool signal = false; // a thread waits in mrun_fwait_sig
    bool shared = false; // on a word that another process can change
    bool host = false;   // in the host, for a system call without an answer
  };

  // The threads that wait in block().
  struct Blocked {
    size_t count = 0;
    bool timeout = false; // one of them has a deadline
    double earliest = 0;  // the first deadline
    std::string text;     // for the message of a deadlock
  };

  Machine &m; // set once

  // --- The threads ---

  std::vector<ThreadP> order; // live threads
  Thread *cur = nullptr;
  Thread *mainThread = nullptr; // null once it has ended
  // the CPU state at the start: threads begin from it (registers cleared)
  Cpu::Context initial = nullptr;
  // --- The clock and the order of waits ---

  // virtual time: the clock jumps when all threads wait for a timeout. The
  // timer thread of Signals reads it without a lock (virtualSkew).
  std::atomic<double> skew{0};
  uint64_t bseq = 0; // counts the waits (Thread::seq)

  // --- What the last run asked for ---

  bool switchAsked = false;   // a system call asks for a thread switch
  bool deferred = false;      // deferCall
  bool handlerStarts = false; // handlerStarted
  // a system call asks to start the run again (a thread was created)
  bool rearm = false;
  // the part of the C library in which a thread is not preempted; setup writes
  // it before the program runs, and it stays the same
  uint64_t libcLo = 0, libcHi = 0;

  double now() const; // the virtual clock, in seconds

  // --- The thread calls (syscall) ---

  // mrun_tnew: BLOCK is the address of the six words of the new thread.
  void createThread(uint64_t block);
  // The new thread B runs on a thread of the host.
  void startHostThread(const uint64_t (&b)[6]);
  // The new thread B joins the others of the scheduler; the run ends.
  void addThread(const uint64_t (&b)[6]);
  // mrun_fwait: waits if the word at ADDRESS holds VALUE. The limit is the
  // third argument register.
  void waitOnWord(uint64_t address, uint64_t value);
  // mrun_fwait_sig: as waitOnWord, but a signal also ends the wait.
  void waitOnWordOrSignal(uint64_t address, uint64_t value);
  // mrun_texit: the current thread ends. WORD, unless 0, is set to 0 and its
  // waiters wake.
  void exitThread(uint64_t word);

  // --- Registers of a thread (control) ---

  // The live thread ID, or null.
  Thread *findThread(uint64_t id);
  // Writes the registers V to BUF, SIZE words at most; their number is the
  // result of the call.
  void returnState(const std::vector<uint64_t> &v, uint64_t buf, uint64_t size);
  // Reads the registers in the CPU into V, or writes V to them (PUT).
  void accessState(std::vector<uint64_t> &v, bool put);
  // With the registers of TH in the CPU: puts the result of a wait that has
  // ended there, so that it is read and written as on macOS. True if it did.
  bool finishWait(Thread *th);
  // accessState for a thread that is not the current one.
  void accessSavedState(Thread *th, std::vector<uint64_t> &v, bool put);
  // control() with real threads: the CPU does it. V holds the words to write.
  void controlHostThread(uint64_t op, uint64_t id, std::vector<uint64_t> &v,
                         uint64_t buf, uint64_t size);

  // --- Choosing the next thread ---

  // The current thread waits on the address KEY, whose word holds VALUE, for at
  // most US microseconds (all ones: no limit). Ends the run.
  void block(uint64_t key, uint32_t value, uint64_t us);

  // Makes up to N threads that wait on KEY ready, all of them for a negative N,
  // in the order in which they began to wait. Returns their number.
  uint64_t wake(uint64_t key, int64_t n);

  // The next thread to run, round robin, or null when all have ended. Waits and
  // moves the clock until one is ready; throws on a deadlock.
  Thread *pick();

  // Makes the threads ready whose wait has ended at the virtual time T.
  Waits wakeThreads(double t);

  // The next thread after the current one that can run, or null.
  Thread *nextReady();

  Blocked blockedThreads() const;

  // Whether something outside the scheduler may still end a wait before the
  // next timeout or TIMER (the time of setitimer, 0: none) comes; then waits a
  // moment for it.
  bool waitOutside(double t, double timer, const Blocked &b, const Waits &w);

  // No wait has ended and nothing outside can end one now: moves the clock to
  // TIMER or the first timeout, or waits for a signal of the host; throws on a
  // deadlock. FIRED: the timer fired while no thread had a timeout.
  void advanceClock(double t, double timer, const Blocked &b, const Waits &w,
                    bool &fired);

  // Sets the registers of a thread that has not run yet.
  void startThread(Thread *th);

  // Saves the state of the current thread, unless it has ended, and loads NXT,
  // with the result of the call that it waited in.
  void switchTo(Thread *nxt);

  uint64_t curPc();
};

#endif // OSXCROSS_MACHO_RUN_CORE_SCHEDULER_H
