#include "core/machine.h"
#include "syscalls/host-terminal.h"
#include <chrono>
#include <csignal>
#include <sys/time.h>
#include <unistd.h>

static double nowS() {
  using namespace std::chrono;
  return duration<double>(system_clock::now().time_since_epoch()).count();
}

// --timeout is checked between the runs of the CPU and enforced inside a run by the CPU backend. Neither
// helps while the loader itself waits in a host call (a read from a pipe or terminal, waitpid), so
// a host timer ends the process a little later. It only runs the signal-safe part of the report.
static void onWatchdog(int) {
  static const char msg[] = "emu-run: time limit reached while the loader waited in a host call\n";

  ssize_t n = write(2, msg, sizeof msg - 1);

  (void)n;
  hostTerminal::restore();
  _exit(EXIT_TIMEOUT);
}

// The timer does not survive a fork: a forked guest process arms it again.
void Machine::armWatchdog() {
  if (watchdogAt <= 0) {
    return;
  }

  struct sigaction sa;
  sa.sa_handler = onWatchdog;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;
  sigaction(SIGALRM, &sa, nullptr);

  double left = watchdogAt - nowS();
  itimerval tv = {{0, 0}, {(time_t)left, (suseconds_t)((left - (time_t)left) * 1e6)}};

  if (left <= 0) {
    tv.it_value = {0, 1};
  }

  setitimer(ITIMER_REAL, &tv, nullptr);
}

// The exit status of a program with real threads. R: how it ended (Cpu::ThreadsResult).
int Machine::threadsResult(int r) {
  if (exitStatus >= 0) {
    return exitStatus;
  }

  if (r == Cpu::AllThreadsEnded) {
    return 0;
  }

  throw Fail(EXIT_TIMEOUT, fmt("time limit reached after %.1fs", nowS() - startedAt));
}

void Machine::endProcess(const std::function<int()>& result) {
  exitWith([&] { return threadsResult(result()); });
}

int Machine::execute(uint64_t entry) {
  const Options& a = args;

  // Execution ends only through exit/abort, a fault, the end of the last thread or the time limit.
  uint64_t until = ai->reg64 ? ~0ull - 15 : 0xfffffff0ull;
  const double t0 = startedAt = nowS(), wall = a.timeout > 0 ? t0 + a.timeout : 0;
  uint64_t used = 0, start = entry;
  bool extend = false;

  if (wall) {
    watchdogAt = wall + 1.0; // the normal checks get a second to end the run first
    armWatchdog();
  }

  auto limit = [&]() {
    return Fail(EXIT_TIMEOUT, fmt("time or instruction limit reached after %.1fs, %s", nowS() - t0,
                                  where().c_str()));
  };

  if (cpu_->realThreads()) { // every guest thread runs on a host thread: nothing to schedule
    uint64_t left = 0;

    if (wall) {
      double s = (wall - nowS()) * 1000000;
      left = s > 1 ? (uint64_t)s : 1;
    }

    return threadsResult(cpu_->runThreads(entry, left));
  }

  // A backend that can (Unicorn) ends a slice only outside the C library itself. Not with --max-insns or a
  // debugger (single steps), which have to end the run inside it too.
  if (!a.maxInsns && !gdb && sched.libcStart() < sched.libcEnd()) {
    cpu_->keepRunningIn(sched.libcStart(), sched.libcEnd());
  }

  for (;;) {
    // Single-threaded runs avoid Unicorn's instruction counter. When a slice
    // ends in non-reentrant libc code, poll again after a short extension.
    uint64_t count = 0;

    if (sched.multi()) {
      // The native runner reads COUNT as a time slice in microseconds.
      if (a.native) {
        count = extend ? std::max(a.sliceUs / 10, 50) : a.sliceUs;
      } else {
        count = extend ? 200 : (uint64_t)a.slice;
      }
    }

    if (a.maxInsns && !a.native) {
      if (used >= a.maxInsns) {
        throw limit();
      }

      count = count ? std::min(count, a.maxInsns - used) : a.maxInsns - used;
    }

    uint64_t timeout = 0;
    if (wall) {
      double left = (wall - nowS()) * 1000000;

      if (left <= 0) {
        throw limit();
      }

      timeout = (uint64_t)left;
    }

    if (gdb) {
      gdb->beforeRun(start, count, timeout);
    }

    sched.clearFlags();
    extend = false;
    Fault f;

    if (!cpu_->run(start, until, timeout, count, f)) {
      uint64_t pc;

      if (cpu_->takeRestart(pc)) {
        start = pc;
        continue;
      }

      if (gdb && gdb->fault(f)) { // the debugger discards the signal
        start = reg(R_PC);
        continue;
      }

      if (sigs.fault(f)) { // a handler of the guest takes it
        start = reg(R_PC);
        continue;
      }

      throw Fail(f.code, f.text + ", " + where(), f.sig);
    }

    if (exitStatus >= 0) {
      break;
    }

    if (gdb && gdb->afterRun()) { // a stop for the debugger, in the thread that ran
      start = reg(R_PC);
      continue;
    }

    // A sigreturn and the signals of the thread that ran, before the scheduler may switch to another one.
    bool signal = sigs.runLoopPoint(true);

    if (exitStatus >= 0) {
      break;
    }

    used += count;
    uint64_t pc = reg(R_PC); // with the Thumb bit on ARM32

    // A single thread runs until a limit, or until the loader interrupts it for a signal (an interruption can
    // also come late, after the signal was taken).
    bool atLimit = (wall && nowS() >= wall) || (a.maxInsns && !a.native && used >= a.maxInsns);

    if (!sched.afterRun(pc, start, extend) && (exitStatus >= 0 || (!signal && atLimit))) {
      break; // the time or instruction limit of a single thread
    }

    sigs.runLoopPoint(false); // the signals of the thread that runs next
    start = reg(R_PC);

    if (exitStatus >= 0) {
      break;
    }
  }

  if (exitStatus < 0) {
    throw limit();
  }

  return exitStatus;
}
