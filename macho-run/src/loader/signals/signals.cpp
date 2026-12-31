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

// The signals of the program, see signals/signals.h.
#include "signals/signals.h"
#include "core/host-wait.h"
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "support/own-descriptors.h"
#include "support/terminal-settings.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/syscalls.h"
#include <sys/stat.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <new>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace {
// Darwin's numbers (sys/signal.h of the SDK).
enum DarwinSignal {
  D_HUP = 1,
  D_INT,
  D_QUIT,
  D_ILL,
  D_TRAP,
  D_ABRT,
  D_EMT,
  D_FPE,
  D_KILL,
  D_BUS,
  D_SEGV,
  D_SYS,
  D_PIPE,
  D_ALRM,
  D_TERM,
  D_URG,
  D_STOP,
  D_TSTP,
  D_CONT,
  D_CHLD,
  D_TTIN,
  D_TTOU,
  D_IO,
  D_XCPU,
  D_XFSZ,
  D_VTALRM,
  D_PROF,
  D_WINCH,
  D_INFO,
  D_USR1,
  D_USR2
};

enum {
  D_SA_ONSTACK = 1,
  D_SA_RESTART = 2,
  D_SA_RESETHAND = 4,
  D_SA_NOCLDSTOP = 8,
  D_SA_NODEFER = 16,
  D_SA_NOCLDWAIT = 32,
  D_SA_SIGINFO = 64
};
enum { D_SS_ONSTACK = 1, D_SS_DISABLE = 4, D_MINSIGSTKSZ = 32768 };

// Linux has neither SIGEMT nor SIGINFO. SIGSTKFLT, which ends a process too and
// has no Darwin number, stands for SIGEMT: a parent under the emulator sees a
// child that SIGEMT ended.
#ifndef SIGEMT
#ifdef SIGSTKFLT
#define SIGEMT SIGSTKFLT
#else
#define SIGEMT 0
#endif
#endif
#ifndef SIGINFO
#define SIGINFO 0
#endif

// Indexed by the signal number of Darwin.
// clang-format off
const int HostSignals[32] = {
    0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, SIGEMT,
    SIGFPE, SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM,
    SIGURG, SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO,
    SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGINFO, SIGUSR1, SIGUSR2,
};
// clang-format on

// Signals from the host that reach a handler of the guest. SIGALRM is the time
// limit of the loader; the faults and SIGABRT of the loader are its own.
bool forwarded(int sig) {
  switch (sig) {
  case D_HUP:
  case D_INT:
  case D_QUIT:
  case D_PIPE:
  case D_TERM:
  case D_URG:
  case D_CHLD:
  case D_IO:
  case D_XCPU:
  case D_XFSZ:
  case D_VTALRM:
  case D_PROF:
  case D_WINCH:
  case D_USR1:
  case D_USR2:
  case D_CONT:
  case D_TSTP:
  case D_TTIN:
  case D_TTOU:
    return true;
  }

  return false;
}

// Whether the default action of a signal ends or stops the program.
bool acts(int sig) {
  switch (sig) {
  case D_URG:
  case D_CONT:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return false;
  }

  return true;
}

const uint32_t Unblockable = 1u << (D_KILL - 1) | 1u << (D_STOP - 1);

uint32_t bit(int sig) { return 1u << (sig - 1); }

Signals *instance; // for the handler of host signals

// The host signal that interrupts a loader thread in a blocking host call. The
// guest never sees it.
int interruptSignal() {
#ifdef SIGRTMIN
  return SIGRTMIN + 3;
#else
  return SIGEMT;
#endif
}

// A host signal arrived in this thread since its host call began: the call may
// have come back short.
thread_local volatile sig_atomic_t signalInCall;

void onInterrupt(int) { signalInCall = 1; }

// this loader thread is between hostCallBegin and hostCallEnd
thread_local bool inHostCall;
thread_local Signals::FdWait *fdWait;

// -NET_RETRY of a network call: the runtime repeats the call.
const int64_t Retry = 0x4000;

// Darwin's layouts (64-bit / 32-bit guests).
struct Layout {
  uint64_t infoSize, infoAddr, infoValue;
  uint64_t ucSize, ucStack, ucLink, ucMcsize, ucMcontext;
  uint64_t mcSize, ssOff;
  int nregs;
};

const Layout &layout(const ArchInfo &ai) {
  static const Layout Arm64 = {104, 24, 32, 56, 8, 32, 40, 48, 816, 16, 34};
  static const Layout Arm64Ilp32 = {64, 24, 28, 32, 8, 20, 24, 28, 816, 16, 34};
  static const Layout X64 = {104, 24, 32, 56, 8, 32, 40, 48, 712, 16, 21};
  static const Layout Arm32 = {64, 24, 28, 32, 8, 20, 24, 28, 340, 12, 17};
  static const Layout I386 = {64, 24, 28, 32, 8, 20, 24, 28, 600, 12, 16};
  return ai.x86   ? (ai.ws == 8 ? X64 : I386)
         : ai.a64 ? (ai.ws == 8 ? Arm64 : Arm64Ilp32)
                  : Arm32;
}

// The width of a register in the thread state of the mcontext (arm64 and
// arm64_32: 8, cpsr 4).
int regWidth(const ArchInfo &ai) {
  return ai.a64 || (ai.x86 && ai.ws == 8) ? 8 : 4;
}

void put(std::vector<uint8_t> &b, uint64_t off, uint64_t v, int n) {
  memcpy(&b[off], &v, n);
}

uint64_t get(const std::vector<uint8_t> &b, uint64_t off, int n) {
  uint64_t v = 0;
  memcpy(&v, &b[off], n);
  return v;
}

// The helper while the loader reaps for SA_NOCLDWAIT, else 0. And whether it
// has reaped since the last dropReaped().
std::atomic<pid_t> reapExcept{0};
std::atomic<bool> reaped{false};

// With --native the host cannot reap for the program: the helper is a child of
// the loader too, and the loader needs its status. All its other children are
// children of the program.
void reapChildren(pid_t helper) {
  for (;;) {
    siginfo_t si;
    si.si_pid = 0;

    if (waitid(P_ALL, 0, &si, WEXITED | WNOHANG | WNOWAIT) != 0 || !si.si_pid ||
        si.si_pid == helper ||
        waitpid(si.si_pid, nullptr, WNOHANG) != si.si_pid) {
      return;
    }

    reaped = true;
  }
}

void onHostSignal(int hs, siginfo_t *si, void *) {
  int saved = errno;
  int sig = Signals::fromHost(hs);

  if (sig == D_CHLD && reapExcept)
    reapChildren(reapExcept);

  if (sig && instance)
    instance->hostArrived(sig, si);

  signalInCall = 1;
  errno = saved;
}
} // namespace

int Signals::toHost(int sig) {
  return sig > 0 && sig < 32 ? HostSignals[sig] : 0;
}

int Signals::fromHost(int hs) {
  for (int i = 1; i < 32; i++)
    if (HostSignals[i] == hs)
      return i;

  return 0;
}

// The status word of wait with Darwin's signal numbers and its encoding of a
// continued child. A host signal without a Darwin number (SIGPWR, the real-time
// signals) keeps its number.
int Signals::darwinStatus(int st) {
  auto darwin = [](int hs) {
    int d = fromHost(hs);
    return d ? d : hs;
  };

  if (WIFSIGNALED(st))
    return darwin(WTERMSIG(st)) | (WCOREDUMP(st) ? 0x80 : 0);

  if (WIFSTOPPED(st))
    return darwin(WSTOPSIG(st)) << 8 | 0x7f;

  if (WIFCONTINUED(st))
    return D_CONT << 8 | 0x7f;

  return st;
}

bool Signals::isCall(uint64_t num) {
  switch (num) {
  case guest::Call::KILL:
  case guest::Call::SIG_ACTION:
  case guest::Call::SIG_PROC_MASK:
  case guest::Call::SIG_PENDING:
  case guest::Call::SIG_ALT_STACK:
  case guest::Call::SET_ITIMER:
  case guest::Call::GET_ITIMER:
  case guest::Call::SIG_SUSPEND:
  case guest::Call::SIG_RETURN:
  case guest::Call::PTHREAD_KILL:
  case guest::Call::PTHREAD_SIG_MASK:
  case guest::Call::SIG_WAIT:
    return true;
  }

  return false;
}

Signals::~Signals() {
  if (watcher.joinable()) {
    {
      std::lock_guard<std::mutex> l(tmu);
      quit = true;
    }

    wake();
    watcher.join();
  }

  if (instance == this)
    instance = nullptr;

  for (auto &kv : threads) {
    for (Frame &f : kv.second.frames)
      if (m.hasCpu())
        m.cpu().contextFree(f.ctx);
  }

  for (int fd : wakeFd)
    if (fd >= 0)
      close(fd);
}

// A program starts with the signals ignored and blocked that its parent ignored
// and blocked. The loader keeps the mask as the program's and unblocks the
// signals on the host, where the masks of the program do not exist.
Signals::Signals(Machine &m) : m(m) {
  sigset_t blocked;

  if (pthread_sigmask(SIG_SETMASK, nullptr, &blocked) != 0)
    return;

  for (int s = 1; s < SIGNAL_COUNT; s++)
    if (toHost(s) && sigismember(&blocked, toHost(s)) == 1)
      startMask |= bit(s);

  sigemptyset(&blocked);
  pthread_sigmask(SIG_SETMASK, &blocked, nullptr);

  for (int s = 1; s < SIGNAL_COUNT; s++) {
    struct sigaction old;

    if (s == D_PIPE ? m.options().ignoresSigpipe
                    : toHost(s) && sigaction(toHost(s), nullptr, &old) == 0 &&
                          old.sa_handler == SIG_IGN) {
      act[s].handler = 1;
    }
  }

  abortIgnored = act[D_ABRT].handler == 1;

  if (act[D_CHLD].handler == 1) {
    // As on macOS, the program can still wait for its children: only its own
    // sigaction gives it SA_NOCLDWAIT.
    setHostAction(D_CHLD);
  }
}

uint64_t Signals::curId() { return m.scheduler().currentId(); }

Signals::Thread &Signals::cur() {
  Thread &t = threads[curId()];

  if (startMask) {
    t.mask = startMask & ~Unblockable;
    startMask = 0;
  }

  return t;
}

// The CPU time that ITIMER_VIRTUAL and ITIMER_PROF count: of the helper PID, or
// without one of the loader. The caller holds the loader lock and tmu. The
// timer thread has only tmu and must not open a descriptor: it would take a low
// number, which the program can use for dup2 at the same time.
void Signals::useCpuTime(int pid) {
  pid = std::max(pid, 0);

  if (pid == cpuPid)
    return;

  if (cpuStat >= 0) {
    close(cpuStat);
    cpuStat = -1;
  }

#ifdef __APPLE__
  // PID is 0: macOS has no --native, and no clock_getcpuclockid
  cpuClock = CLOCK_PROCESS_CPUTIME_ID;
#else
  clockid_t ck;
  cpuClock =
      pid && clock_getcpuclockid(pid, &ck) == 0 ? ck : CLOCK_PROCESS_CPUTIME_ID;
#endif
  cpuPid = pid;

  if (pid) {
    LoaderFdLimit raised;
    cpuStat = loaderFd(open(("/proc/" + std::to_string(pid) + "/stat").c_str(),
                            O_RDONLY | O_CLOEXEC));
  }
}

// The CPU time of the program: of the helper of --native, else of the loader,
// which runs the program under Unicorn. USER_ONLY (ITIMER_VIRTUAL): the user
// time; of the helper from /proc/<pid>/stat (clock ticks).
double Signals::cpuNow(bool userOnly) {
  timespec ts;

  if (userOnly && cpuPid > 0) {
    char buf[1024];
    ssize_t n = pread(cpuStat, buf, sizeof buf - 1, 0);
    const char *p = n > 0 ? (buf[n] = 0, strrchr(buf, ')')) : nullptr;
    unsigned long utime = 0;

    // After the name: state, then fields 4 to 13, then utime (field 14).
    if (p && sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu",
                    &utime) == 1) {
      return (double)utime / sysconf(_SC_CLK_TCK);
    }

    return 0;
  }

  if (userOnly) {
    rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6;
  }

  if (clock_gettime(cpuClock, &ts) != 0)
    return 0;

  return ts.tv_sec + ts.tv_nsec / 1e9;
}

double Signals::now() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9 + m.scheduler().virtualSkew();
}

bool Signals::inLibc(uint64_t pc) { return m.scheduler().inLibc(pc); }

// Whether PC is where a system call returns in its stub; NUM is then the number
// of the call.
bool Signals::afterStubCall(uint64_t pc, uint64_t &num) {
  const ArchInfo &ai = m.arch();
  if (ai.x86 && ai.ws == 4) { // movl $num, %eax; int $0x80
    uint8_t b[7];

    if (!m.mem().read(pc - 7, b, 7) || b[0] != 0xb8 || b[5] != 0xcd ||
        b[6] != 0x80) {
      return false;
    }

    num = b[1] | b[2] << 8 | b[3] << 16 | (uint64_t)b[4] << 24;
  } else if (ai.x86) { // movl $num, %eax; movq %rcx, %r10; syscall
    uint8_t b[10];

    if (!m.mem().read(pc - 10, b, 10) || b[0] != 0xb8 || b[8] != 0x0f ||
        b[9] != 0x05) {
      return false;
    }

    num = b[1] | b[2] << 8 | b[3] << 16 | (uint64_t)b[4] << 24;
  } else {
    uint32_t insn = 0;

    if ((pc & 1) || !m.mem().read((pc & ~1ull) - 4, &insn, 4) ||
        insn != (ai.a64 ? 0xd4001001u : 0xef000080u)) {
      return false; // not after svc #0x80 (the stubs are ARM code)
    }

    num = m.reg(Reg::NUMBER) &
          0xffffffff; // the stubs leave the number in x16 or r12
  }

  return true;
}

// Whether PC is where a system call of the program returns, not one of the C
// library: the stub holds no state of the library, so the thread can be
// preempted there.
bool Signals::atUserCall(uint64_t pc) {
  uint64_t num;
  return afterStubCall(pc, num) && !inLibc(returnAddress());
}

// Whether a signal from outside may interrupt the thread at PC: outside the C
// library, or where a system call that waits returns (a futex wait, wait4), as
// Darwin interrupts such calls too. Not after sigsuspend: its handler runs
// before the call returns -EINTR (and a run after a result of 1 would leave it
// waiting). Elsewhere in the C library the handler could find its locks held.
bool Signals::asyncOk(uint64_t pc) {
  uint64_t num;

  if (!inLibc(pc))
    return true;

  if (!afterStubCall(pc, num))
    return false;

  // A wait that a handler with SA_RESTART interrupted is repeated (-NET_RETRY):
  // the repeated call takes the signal and ends with EINTR, or restarts after
  // the handler.
  if (num == guest::Call::WAIT &&
      (int32_t)m.reg(Reg::RESULT) == -(int32_t)Retry)
    return false;

  return num == guest::Call::THREAD_WAIT ||
         num == guest::Call::THREAD_WAIT_SIGNAL || num == guest::Call::WAIT;
}

// Where the system call stub returns to: the caller, which tells whether the
// call came from the C library.
uint64_t Signals::returnAddress() {
  if (m.arch().x86) {
    // The i386 stubs push four registers before they trap.
    uint64_t r = 0;
    const int ws = m.arch().ws;
    m.mem().read(m.reg(Reg::SP) + (ws == 4 ? 16 : 0), &r, ws);
    return r;
  }

  return m.reg(Reg::LR);
}

// ---- fork ----

pid_t Signals::fork() {
  sigset_t all, old;

  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);
  tmu.lock();
  wmu.lock();
  Kqueues::forkLock(true);
  m.cpu().forkLock(true);

  // named after the first process of the run: the child must not choose one of
  // its own
  machSessionDir();
  pid_t pid = ::fork();
  int e = errno;

  m.cpu().forkLock(false);
  Kqueues::forkLock(false);
  wmu.unlock();
  tmu.unlock();

  const bool watched = pid == 0 && forkChild();

  pthread_sigmask(SIG_SETMASK, &old, nullptr);

  if (watched)
    startWatcher();

  errno = e;
  return pid;
}

// The child: only the current thread exists, no signal is pending and no timer
// runs. The actions, the mask and the alternate stack stay. True when the timer
// thread has to start again.
bool Signals::forkChild() {
  const uint64_t id = curId();

  m.cpu().forkedChild();
  m.markGuestChild();
  allowPoll();
  terminal::forked();

  for (auto it = threads.begin(); it != threads.end();) {
    if (it->first == id) {
      it->second.pending = 0;
      ++it;
      continue;
    }

    for (Frame &f : it->second.frames)
      m.cpu().contextFree(f.ctx);

    it = threads.erase(it);
  }

  procPending = 0;
  hostPending = 0;
  stopped = false;
  waitsEnd = false;
  kickIds.clear();
  urgent = fresh = false;
  refused = 0;
  repeatAt = runUntil = 0;
  hostWaiters.clear();
  fdWaits.clear();
  timerAt = timerInterval = 0;
  cpuAt[0] = cpuAt[1] = cpuInterval[0] = cpuInterval[1] = 0;

  if (!watcher.joinable())
    return false;

  // The thread is the parent's. Its handle and what it waited on start again.
  new (&watcher) std::thread;
  new (&tcv) std::condition_variable;

  for (int &fd : wakeFd) {
    close(fd);
    fd = -1;
  }

  return true;
}

// ---- The thread that fires the timer and interrupts the CPU ----

// Darwin gives si_code 0 for kill, and for SIGCHLD the CLD_ codes (the same
// numbers as on Linux) with the status of the child: the exit status, or the
// signal number of Darwin.
void Signals::hostArrived(int sig, const siginfo_t *si) {
  HostInfo &h = hostInfo[sig];
  int status = si->si_status;

  if (sig == D_CHLD && si->si_code == CLD_CONTINUED)
    return; // Darwin sends no SIGCHLD when a child continues

  if (sig == D_CHLD && si->si_code != CLD_EXITED) {
    int d = fromHost(status);
    status = d ? d : status;
  }

  h.code = sig == D_CHLD ? si->si_code : 0;
  h.pid = si->si_pid;
  h.uid = si->si_uid;
  h.status = status;
  // before hostPending: a kevent that takes the signal must also see the count
  Kqueues::noteSignal(sig);
  hostPending.fetch_or(bit(sig));

  if (!(refused & bit(sig)))
    urgent = true;

  wake();
}

void Signals::wake() {
  if (wakeFd[1] >= 0) {
    char c = 0;
    ssize_t n = write(wakeFd[1], &c, 1);
    (void)n;
  }
}

void Signals::startWatcher() {
  if (watcher.joinable())
    return;

  interruptible = true;

  if (wakeFd[0] < 0) {
    LoaderFdLimit raised;

    if (pipe(wakeFd) != 0)
      throw Fail(EXIT_INTERNAL, "pipe failed");

    for (int &fd : wakeFd) {
      fd = loaderFd(fd);
      fcntl(fd, F_SETFD, FD_CLOEXEC);
      fcntl(fd, F_SETFL, O_NONBLOCK);
    }
  }

  m.cpu().allowKicks();
  instance = this;
  quit = false;
  watcher = std::thread([this] { watch(); });
}

// How often threads inside the C library are interrupted while a signal waits.
// The helper answers such an interruption itself (Cpu::holdSignal), which takes
// a few microseconds.
const double PROBE = 0.00005;

// A thread was interrupted. REFUSAL: a signal waits because the thread is
// inside the C library. The program runs a while before the next interruption
// for the timer or for waiting signals: one that comes at once finds the thread
// at the same instruction, and the program stops. The pause depends on how long
// the interruption took, as slow CPUs need up to half a millisecond for one.
// The caller holds tmu.
void Signals::interrupted(bool refusal) {
  const double t = now();
  const double cost = std::min(std::max(t - kickedAt, 0.00002), 0.0005);

  runUntil = t + 2 * cost;

  if (refusal)
    repeatAt = t + (m.cpu().realThreads() ? PROBE : 3 * cost);
}

// A timer of the loader fired. The caller holds tmu.
void Signals::timerFired(int sig) {
  hostPending.fetch_or(bit(sig));

  if (!(refused & bit(sig))) {
    fresh = true;
    repeatAt = std::min(repeatAt, runUntil);
  }
}

// Wakes up for the timer, a signal of the host or a signal that waits, and
// interrupts the CPU so that the loader gets the thread. An interruption can be
// lost (Unicorn forgets a stop that comes just before it starts): while signals
// wait to be taken, the thread tries again, at the latest after a millisecond.
void Signals::watch() {
  std::unique_lock<std::mutex> l(tmu);
  // host calls to interrupt again: a host signal can come just before the call
  // blocks
  int again = 0;
  double hostCallsAt = 0; // when they are due

  while (!quit) {
    bool kick = urgent.exchange(false);

    Kqueues::notifyNoted();
    fireTimerLocked();

    // ITIMER_VIRTUAL: SIGVTALRM, ITIMER_PROF: SIGPROF, from the program itself
    for (int k = 0; k < 2; k++) {
      double c = cpuAt[k] > 0 ? cpuNow(k == 0) : 0;

      if (cpuAt[k] > 0 && c >= cpuAt[k]) {
        int sig = k ? D_PROF : D_VTALRM;
        hostInfo[sig].code = 0;
        hostInfo[sig].pid = getpid();
        hostInfo[sig].uid = getuid();
        timerFired(sig);
        cpuAt[k] =
            cpuInterval[k] > 0 ? std::max(cpuAt[k] + cpuInterval[k], c) : 0;
      }
    }

    const double t = now();
    const bool waiting = hostPending.load() || !kickIds.empty();

    if (kick || (waiting && t >= repeatAt)) {
      if (kick || fresh) {
        m.cpu().newSignal();
        fresh = false;
        hostCallsAt = 0;
      }

      again = 10;
      kickedAt = t;
      repeatAt = t + (refused && m.cpu().realThreads() ? PROBE : 0.001);
      stopped = true;

      if (kickIds.empty() || hostPending.load())
        m.cpu().kick();

      for (uint64_t id : kickIds)
        m.cpu().kickThread(id);

      tcv.notify_all();
    }

    if ((waitsEnd || again > 0) && t >= hostCallsAt) {
      again = std::max(again - 1, 0);
      hostCallsAt = t + 0.002;
      interruptHostCalls();
    }

    double wait = 1.0;

    if (timerAt > 0)
      wait = std::min(wait, timerAt - now());

    if (cpuAt[0] > 0 || cpuAt[1] > 0) // the CPU time is polled
      wait = std::min(wait, 0.002);

    if (waitsEnd || again > 0)
      wait = std::min(wait, hostCallsAt - now());

    if (waiting)
      wait = std::min(wait, repeatAt - now());

    l.unlock();
    pollfd p = {wakeFd[0], POLLIN, 0};
#ifdef __APPLE__
    poll(&p, 1, wait > 0 ? (int)(wait * 1000) + 1 : 0);
#else
    wait = std::max(wait, 0.0);
    timespec ts = {(time_t)wait, (long)((wait - (time_t)wait) * 1e9)};
    ppoll(&p, 1, &ts, nullptr);
#endif
    char buf[64];

    while (read(wakeFd[0], buf, sizeof buf) > 0) {
    }

    l.lock();
  }
}

void Signals::setHostAction(int sig) {
  int hs = toHost(sig);

  if (!hs || !forwarded(sig))
    return;

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sigfillset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_SIGINFO;

  // The host reaps the children itself with SA_NOCLDWAIT, as xnu does. Not with
  // --native: the helper is a child of the loader, which needs its status, so
  // the handler of the loader reaps the others. Linux also reaps with SIG_IGN.
  const bool reapsHelper = sig == D_CHLD && m.options().native;
  const bool reaps =
      reapsHelper && (chldFlags & D_SA_NOCLDWAIT) && m.cpu().hostPid() > 0;

  if (sig == D_CHLD) {
    sa.sa_flags |=
        (chldFlags & D_SA_NOCLDSTOP ? SA_NOCLDSTOP : 0) |
        (chldFlags & D_SA_NOCLDWAIT && !reapsHelper ? SA_NOCLDWAIT : 0);
  }

  // An ignored signal, or one whose default is to ignore it, still counts for a
  // kqueue (watchSignal); collectHost drops it again.
  bool counted = kqWatched & bit(sig) && sig != D_PIPE &&
                 (act[sig].handler == 1 ||
                  (act[sig].handler == 0 && (sig == D_URG || sig == D_CHLD ||
                                             sig == D_IO || sig == D_WINCH)));

  if (sig == D_CHLD)
    reapExcept = reaps ? m.cpu().hostPid() : 0;

  if (counted) {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  } else if (reaps && act[sig].handler <= 1) {
    instance = this;
    sa.sa_sigaction = onHostSignal;

    // A thread that already waits for any child has to learn that the last one
    // is gone.
    if (m.syscalls().childProcesses().waitingForChildren())
      startWatcher();
  } else if (sig == D_PIPE) {
    // main(): a write to a closed pipe fails with EPIPE; sigpipe() sends the
    // signal
    sa.sa_handler = SIG_IGN;
  } else if (act[sig].handler == 0 && (heldBack & bit(sig)) && acts(sig)) {
    // the signal waits in hostPending until a thread unblocks it
    instance = this;
    sa.sa_sigaction = onHostSignal;
  } else if (act[sig].handler == 0) {
    sa.sa_handler = terminal::defaultHandler(hs);
  } else if (act[sig].handler == 1) {
    // SIG_DFL ignores SIGCHLD too, and the host does not reap the children.
    sa.sa_handler =
        reapsHelper || (sig == D_CHLD && !(chldFlags & D_SA_NOCLDWAIT))
            ? SIG_DFL
            : SIG_IGN;
  } else {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  }

  sigaction(hs, &sa, nullptr);
}

// After a change of a mask. The host does not know the masks: its default
// action would end or stop the program although every thread blocks the signal.
// SIGTTIN and SIGTTOU are blocked on the host, because its terminal calls
// depend on it: a background process that blocks SIGTTOU may call tcsetpgrp, as
// the shells do, and gets no signal.
void Signals::masksChanged() {
  uint32_t all = ~Unblockable;

  for (auto &kv : threads)
    all &= kv.second.mask;

  const uint32_t terminal = bit(D_TTIN) | bit(D_TTOU);
  auto self = threads.find(curId());
  // this thread of the loader works for one thread
  const bool own = m.cpu().realThreads() || CallWorkers::onWorker();
  const uint32_t mask = own && self != threads.end() ? self->second.mask : all;
  // the terminal signals that this thread of the loader blocks; ~0: unknown
  static thread_local uint32_t onHost = ~0u;

  if ((mask & terminal) != onHost) {
    onHost = mask & terminal;

    for (int sig : {D_TTIN, D_TTOU}) {
      sigset_t s;
      sigemptyset(&s);
      sigaddset(&s, toHost(sig));
      pthread_sigmask(onHost & bit(sig) ? SIG_BLOCK : SIG_UNBLOCK, &s, nullptr);
    }
  }

  const uint32_t changed = (all ^ heldBack) & ~terminal;
  heldBack = all;

  for (int sig = 1; changed && sig < SIGNAL_COUNT; sig++)
    if ((changed & bit(sig)) && act[sig].handler == 0 && acts(sig))
      setHostAction(sig);
}

void Signals::watchSignal(int sig) {
  if (sig > 0 && sig < SIGNAL_COUNT && !(kqWatched & bit(sig))) {
    kqWatched |= bit(sig);
    setHostAction(sig);
  }
}

void Signals::dropReaped() {
  if (reaped.exchange(false))
    m.syscalls().childProcesses().forgetReaped();
}

void Signals::collectHost() {
  uint32_t b = hostPending.exchange(0);
  dropReaped();

  for (int s = 1; s < SIGNAL_COUNT; s++) {
    // xnu sends no SIGCHLD to a parent with SA_NOCLDWAIT; Linux does.
    if (b & bit(s) && !discarded(s) &&
        !(s == D_CHLD && (chldFlags & D_SA_NOCLDWAIT))) {
      procPending |= bit(s);
      procInfo[s] = Info();
      procInfo[s].code = hostInfo[s].code;
      procInfo[s].pid = hostInfo[s].pid;
      procInfo[s].uid = hostInfo[s].uid;
      procInfo[s].status = hostInfo[s].status;
    }
  }
}

// Darwin drops a signal that is ignored, by SIG_IGN or by a default action that
// ignores it, also when it is blocked; SIGCONT is kept (p_sigignore in xnu's
// setsigvec).
bool Signals::discarded(int sig) {
  if (sig == D_KILL || sig == D_STOP)
    return false;

  switch (sig) {
  case D_URG:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return act[sig].handler <= 1;
  }

  return act[sig].handler == 1;
}

void Signals::raiseProc(int sig, const Info &i) {
  // Darwin counts signals sent to the process, even blocked or ignored ones
  Kqueues::noteSignal(sig);
  Kqueues::notify();

  if (discarded(sig))
    return;

  procPending |= bit(sig);
  procInfo[sig] = i;
}

// A write to a pipe or socket that nothing reads: the loader ignores SIGPIPE
// itself, so the calls fail with EPIPE and this sends the signal that Darwin's
// kernel sends.
void Signals::sigpipe() {
  Thread &t = cur();
  Info i;
  i.pid = getpid();
  i.uid = getuid();
  raiseThread(t, D_PIPE, i);
  t.sync = true;
}

void Signals::raiseThread(Thread &t, int sig, const Info &i) {
  if (discarded(sig))
    return;

  t.pending |= bit(sig);
  t.info[sig] = i;
}

// ---- Delivery ----

void Signals::abortProgram() {
  act[D_ABRT] = Action();
  defaultAction(D_ABRT);
}

void Signals::defaultAction(int sig) {
  switch (sig) {
  case D_URG:
  case D_CONT:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return;

  // The loader stops by the same signal (the host's default action), so that
  // the parent sees which one, and the helper of --native with it. A signal to
  // the thread itself stops it before pthread_kill returns.
  case D_STOP:
  case D_TSTP:
  case D_TTIN:
  case D_TTOU: {
    int hs = toHost(sig);

    m.cpu().signalHelper(SIGSTOP);
    terminal::suspend(); // the shell gets the terminal as it was

    if (sig != D_STOP)
      signal(hs, SIG_DFL);

    pthread_kill(pthread_self(), hs);

    if (sig != D_STOP)
      setHostAction(sig);

    terminal::resume();
    m.cpu().signalHelper(SIGCONT);

    return;
  }
  }

  // The loader ends by the signal itself, so that a waiting parent sees it. No
  // core file of the loader.
  fflush(nullptr);
  m.shutdown();
  m.syscalls().childProcesses().reportTimes();
  machSessionCleanup();
  terminal::restore();
  int hs = toHost(sig);

  if (hs) {
    rlimit r = {0, 0};
    setrlimit(RLIMIT_CORE, &r);
#ifdef __linux__
    // a core_pattern that pipes to a program ignores the limit of 0, and sets
    // the core bit
    prctl(PR_SET_DUMPABLE, 0);
#endif
    if (hs != SIGABRT || abortIgnored)
      signal(hs, SIG_DFL);

    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, hs);
    pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
    // To this thread: it takes the signal before pthread_kill returns. The
    // timer thread could take one to the process, and _exit below would win.
    pthread_kill(pthread_self(), hs);
  }

  _exit(128 + sig);
}

// Delivers the first pending signal that the thread does not block. ASYNC: the
// thread was interrupted from outside, or a system call returns; at a PC where
// asyncOk refuses, the signal waits and the thread is interrupted again later.
// INTERRUPTION: the thread is here because it was interrupted.
bool Signals::deliverPending(Thread &t, bool async, uint64_t pc,
                             bool interruption) {
  bool delivered = false;

  for (;;) {
    uint32_t ready = (procPending | t.pending) & ~t.mask;

    if (!ready)
      return delivered;

    if (async && !asyncOk(pc)) {
      std::lock_guard<std::mutex> l(tmu);
      const bool first = kickIds.insert(curId()).second;
      refused |= ready;
      m.cpu().holdSignal(curId(), t.seen);
      startWatcher();

      if (interruption)
        interrupted(true);

      if (interruption || first) // the thread of the timer waits until then
        wake();

      return delivered;
    }

    if (interruption) {
      std::lock_guard<std::mutex> l(tmu);
      interrupted(false);
      interruption = false;
    }

    int sig = __builtin_ctz(ready) + 1;
    Info i;
    refused &= ~bit(sig);

    if (t.pending & bit(sig)) {
      i = t.info[sig];
      t.pending &= ~bit(sig);
    } else {
      i = procInfo[sig];
      procPending &= ~bit(sig);
    }

    if (sig == D_KILL || sig == D_STOP || act[sig].handler == 0) {
      defaultAction(sig);

      if (m.exitStatus >= 0)
        return delivered;

      continue;
    }

    if (act[sig].handler == 1)
      continue;

    // As xnu's bsd_ast, every signal that can be taken now gets its frame, each
    // on top of the one before: the last handler runs first, and its sigreturn
    // starts the handler below it.
    deliver(t, sig, i);
    delivered = true;
    async = false;
  }
}

// The frame: siginfo_t, ucontext_t and the mcontext below the stack pointer (or
// at the top of the alternate stack), each 16 byte aligned. The handler gets
// them as on Darwin: handler(sig, info, uc).
bool Signals::deliver(Thread &t, int sig, const Info &i) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();
  const Action a = act[sig];
  const int ws = ai.ws;
  std::vector<uint64_t> st = c.threadState();

  if (ai.a64) {
    // a function may have signed it already; sigreturn restores the signature
    st[LR] = c.stripPointer(st[LR]);
  }

  uint64_t sp = c.reg(Reg::SP) & ai.mask;
  bool altOn = t.altSize && !(t.altFlags & D_SS_DISABLE);
  const bool wasOnAlt = altOn && sp - t.altSp < t.altSize;
  bool onAlt = wasOnAlt, switched = false;
  uint64_t top = sp - 128; // the red zone of x86_64 and arm64

  if ((a.flags & D_SA_ONSTACK) && altOn && !onAlt) {
    top = t.altSp + t.altSize;
    onAlt = switched = true;
  }

  uint64_t mc = (top - offsets.mcSize) & ~15ull;
  uint64_t uc = (mc - offsets.ucSize) & ~15ull;
  uint64_t info = (uc - offsets.infoSize) & ~15ull;
  std::vector<uint8_t> bi(offsets.infoSize), bu(offsets.ucSize),
      bm(offsets.mcSize);

  // xnu's sendsig: si_addr is the pc for a signal that is not a fault, and
  // si_status the signal number for one that kill, raise, a timer or a write to
  // a pipe without a reader sent (macOS 26; W_EXITCODE(signum, 0) in xnu's
  // kill).
  uint64_t pc = c.reg(Reg::PC) & ai.mask & (ai.a64 || ai.x86 ? ~0ull : ~1ull);
  int status = i.status;

  if (!i.fault && sig != D_CHLD)
    status = sig;

  put(bi, 0, sig, 4);
  put(bi, 8, i.code, 4);
  put(bi, 12, i.pid, 4);
  put(bi, 16, i.uid, 4);
  put(bi, 20, status, 4);
  put(bi, offsets.infoAddr, i.fault ? i.addr : pc, ws);
  put(bi, offsets.infoValue, i.value, ws);

  // The handler runs with the current mask (that of sigsuspend) and the
  // handler's; uc_sigmask is the one to return to.
  const uint32_t current = t.mask;
  uint32_t saved = t.hasSaved ? t.savedMask : t.mask;
  t.hasSaved = false;

  // uc_onstack and SS_ONSTACK: whether the interrupted code ran on the
  // alternate stack; uc_stack: the stack pointer of the frame and the size of
  // the alternate stack when the signal switched to it (sendsig_fill_uctx of
  // xnu).
  put(bu, 0, wasOnAlt, 4);
  put(bu, 4, saved, 4);
  put(bu, offsets.ucStack, info, ws);
  put(bu, offsets.ucStack + ws, switched ? t.altSize : 0, ws);
  put(bu, offsets.ucStack + 2 * ws, wasOnAlt ? D_SS_ONSTACK : 0, 4);
  put(bu, offsets.ucMcsize, offsets.mcSize, ws);
  put(bu, offsets.ucMcontext, mc, ws);

  // The exception state: the fault address in far (arm64: __far at 0; ARM:
  // __far at 8; x86: __faultvaddr at 8).
  const int rw = regWidth(ai);

  if (sig == D_SEGV || sig == D_BUS) {
    put(bm, ai.a64 ? 0 : 8, i.addr, rw);

    // The kind of access, which AddressSanitizer reports (READ or WRITE).
    // x86_64: __trapno T_PGFLT (14) at 0 and the page fault error code in __err
    // at 4 (user mode, write, protection: 4, 2, 1; a null read is 4 and a null
    // write 6 on macOS 26). arm64: __esr at 8 with the class of a data or
    // instruction abort from EL0 (0x24 or 0x20), IL and WnR (bit 6); its fault
    // status code stays 0.
    if (i.access && ai.x86 && ai.wide) {
      put(bm, 0, 14, 2);
      put(bm, 4, 4 | (i.access == 2 ? 2 : 0) | (i.code == 2 ? 1 : 0), 4);
    } else if (i.access && ai.a64) {
      put(bm, 8,
          (i.access == 3 ? 0x20u : 0x24u) << 26 | 1u << 25 |
              (i.access == 2 ? 1u << 6 : 0),
          4);
    }
  }

  for (int r = 0; r < offsets.nregs && r < (int)st.size(); r++) {
    // cpsr is 4 bytes
    put(bm, offsets.ssOff + rw * r, st[r], ai.a64 && r == 33 ? 4 : rw);
  }

  // __opaque_flags behind cpsr: __DARWIN_ARM_THREAD_STATE64_FLAGS_NO_PTRAUTH,
  // fp, lr, sp and pc are not signed for the accessors of
  // <mach/arm/_structs.h>.
  if (m.arm64e())
    put(bm, offsets.ssOff + 33 * 8 + 4, 1, 4);

  if (!c.write(info, bi.data(), bi.size()) ||
      !c.write(uc, bu.data(), bu.size()) ||
      !c.write(mc, bm.data(), bm.size())) {
    // xnu sends SIGILL when it cannot write the frame, as after a stack
    // overflow without an alternate stack.
    throw Fail(EXIT_WRITE_FAULT,
               fmt("cannot write the frame of signal %d below 0x%llx, ", sig,
                   (unsigned long long)top) +
                   m.where(),
               4);
  }

  Frame f = {uc, c.contextSave()};
  t.frames.push_back(f);

  // handlers left with longjmp: their frames are gone
  if (t.frames.size() > 64) {
    c.contextFree(t.frames.front().ctx);
    t.frames.erase(t.frames.begin());
  }

  t.mask = (current | a.mask | (a.flags & D_SA_NODEFER ? 0 : bit(sig))) &
           ~Unblockable;

  // SA_RESETHAND: the handler becomes SIG_DFL and SA_SIGINFO and SA_NODEFER go;
  // the mask, SA_ONSTACK and SA_RESTART stay. xnu's postsig does not reset
  // SIGILL and SIGTRAP.
  if ((a.flags & D_SA_RESETHAND) && sig != D_ILL && sig != D_TRAP) {
    act[sig].handler = 0;
    act[sig].flags &= ~(uint32_t)(D_SA_SIGINFO | D_SA_NODEFER);
    setHostAction(sig);
  }

  c.setReg(Reg::PC, tramp);
  c.setReg(Reg::ARG0, a.handler);
  c.setReg(Reg::ARG1, sig);
  c.setReg(Reg::ARG2, info);
  c.setReg(Reg::ARG3, uc);
  c.setReg(Reg::SP, info);
  return true;
}

void Signals::sigreturn(Thread &t) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();
  uint64_t uc = t.returnUc;
  t.returnUc = 0;
  bool restored = false;

  for (size_t k = t.frames.size(); k-- > 0;) {
    if (t.frames[k].uc == uc) {
      c.contextRestore(t.frames[k].ctx);

      for (size_t j = k; j < t.frames.size(); j++)
        c.contextFree(t.frames[j].ctx);

      t.frames.resize(k);
      restored = true;
      break;
    }
  }

  std::vector<uint8_t> bu(offsets.ucSize), bm(offsets.mcSize);

  if (!c.read(uc, bu.data(), bu.size()) ||
      !c.read(get(bu, offsets.ucMcontext, ai.ws), bm.data(), bm.size())) {
    throw Fail(EXIT_READ_FAULT, fmt("sigreturn: no context at 0x%llx, ",
                                    (unsigned long long)uc) +
                                    m.where());
  }

  std::vector<uint64_t> st(offsets.nregs);
  const int rw = regWidth(ai);

  for (int r = 0; r < offsets.nregs; r++)
    st[r] = get(bm, offsets.ssOff + rw * r, ai.a64 && r == 33 ? 4 : rw);

  if (ai.a64 && restored)
    st[LR] = keepSignature(c, c.threadState()[LR], st[LR]);

  c.setThreadState(st);
  t.mask = (uint32_t)get(bu, 4, 4) & ~Unblockable;
  masksChanged();
}

bool Signals::fault(const Fault &f) {
  if (!f.sig)
    return false;

  Thread &t = cur();
  const Action &a = act[f.sig];

  if ((t.mask & bit(f.sig)) || a.handler <= 1) {
    // Darwin ends a program whose fault is blocked or ignored, too
    return false;
  }

  Info i;
  i.code = f.sigCode;
  i.addr = f.addr;
  i.fault = true;
  i.access = f.access;
  return deliver(t, f.sig, i);
}

void Signals::faultLater(const Fault &f) {
  Thread &t = cur();
  t.hasFault = true;
  t.fault = f;
  stopped = true;
#if HAVE_DYNARMIC
  // dynarmic: the thread has stopped, and threadPoint follows
  if (m.cpu().realThreads())
    return;
#endif
  m.cpu().stop();
}

// The current thread may have taken a signal: no more interruptions for threads
// that have none left to take.
void Signals::settle(Thread &t) {
  masksChanged();

  if (!((procPending | t.pending) & ~t.mask)) {
    std::lock_guard<std::mutex> l(tmu);

    for (auto it = kickIds.begin(); it != kickIds.end();) {
      auto th = threads.find(*it);
      const bool ready =
          th != threads.end() &&
          ((procPending | th->second.pending) & ~th->second.mask);

      if (ready) {
        ++it;
      } else {
        m.cpu().holdSignal(*it, 0);
        it = kickIds.erase(it);
      }
    }

    if (refused && kickIds.empty())
      refused = 0;
  }
}

// A thread other than the current one has a signal that it could take:
// interrupt it until the loader gets it, at once if the current one cannot take
// the signal.
void Signals::checkOthers() {
  const uint64_t id = curId();

  for (auto &kv : threads) {
    const uint32_t ready = (procPending | kv.second.pending) & ~kv.second.mask;

    if (kv.first != id && ready) {
      std::lock_guard<std::mutex> l(tmu);

      if (!kickIds.insert(kv.first).second)
        continue;

      startWatcher();

      if (ready & ~refused)
        urgent = true;

      wake();
      return;
    }
  }
}

bool Signals::runLoopPoint(bool beforeSwitch) {
  bool was = stopped.exchange(false);
  Thread &t = cur();

  if (t.hasFault) {
    t.hasFault = false;
    Fault f = t.fault;

    if (!fault(f))
      throw Fail(f.code, m.faultMessage(f) + ", " + m.where(), f.sig);

    return true;
  }

  collectHost();

  if (t.returnUc)
    sigreturn(t);

  bool sync = t.sync;
  t.sync = false;

  // Before the switch the thread may have blocked; the scheduler then sets its
  // result register when it resumes, so only its own signals (raise, kill, an
  // unblocked mask) are delivered here.
  if (sync || !beforeSwitch)
    deliverPending(t, !sync, m.reg(Reg::PC), was);

  if (t.hasSaved) { // sigsuspend without a delivered signal
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  settle(t);
  checkOthers();
  return was;
}

void Signals::threadPoint(bool afterCall) {
  Thread &t = cur();
#if HAVE_DYNARMIC
  if (t.hasFault) {
    t.hasFault = false;
    m.threadFault(Fault(t.fault));
    return;
  }
#endif
  t.seen = m.cpu().signalNumber();
  collectHost();
  bool sync = t.sync;
  t.sync = false;

  // a signal that the handler left pending arrives now, as after sigprocmask
  if (t.returnUc) {
    sigreturn(t);
    sync = true;
  }

  uint64_t pc = afterCall ? returnAddress() : m.reg(Reg::PC);
  deliverPending(t, !sync, pc, !afterCall);

  if (t.hasSaved) {
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  settle(t);
  checkOthers();
}

// After a system call (Unicorn and green threads): stop the run when the thread
// has a signal to take now.
void Signals::afterCall() {
  if (m.cpu().realThreads())
    return; // threadPoint follows

  Thread &t = cur();
  collectHost();

  bool ready = ((procPending | t.pending) & ~t.mask) != 0;

  if (t.returnUc || t.sync || (ready && !inLibc(returnAddress()))) {
    t.sync = true;
    stopped = true;
    m.cpu().stop();
  }
}

// ---- System calls ----

void Signals::sysSigsuspend(Thread &t, uint32_t mask) {
  t.savedMask = t.mask;
  t.hasSaved = true;
  t.mask = mask & ~Unblockable;
  masksChanged();

  auto ready = [&]() {
    collectHost();
    return ((procPending | t.pending) & ~t.mask) != 0;
  };

  // The loader waits here for a signal from outside or from another thread.
  if (!ready()) {
    if (m.syscalls().cooperative()) {
      t.mask = t.savedMask;
      t.hasSaved = false;
      masksChanged();
      m.syscalls().defer();
    }

    if (!m.cpu().realThreads() && !m.scheduler().multi() && timerAt <= 0 &&
        !watcher.joinable() && !canArrive(~t.mask)) {
      t.mask = t.savedMask;
      t.hasSaved = false;
      throw Fail(EXIT_DEADLOCK,
                 "sigsuspend waits for a signal that nothing can send, " +
                     m.where());
    }

    // before tmu: the loader lock is taken while tmu is free
    HostWait unlocked(m);
    std::unique_lock<std::mutex> l(tmu);
    double wait = 0.05;

    if (timerAt > 0)
      wait = std::min(wait, timerAt - now());

    if (wait > 0 && !hostPending.load())
      tcv.wait_for(l, std::chrono::duration<double>(wait));
  }

  if (ready()) {
    // the handler runs with MASK; its sigreturn restores the mask from before
    m.setRet(-darwin::INTERRUPTED);
    t.sync = true;
    return;
  }

  t.mask = t.savedMask;
  t.hasSaved = false;
  masksChanged();
  m.setRet(1); // nothing yet: ask again
}

void Signals::syscall(uint64_t num) {
  const ArchInfo &ai = m.arch();
  Memory &mem = m.mem();
  const uint64_t r0 = m.reg(Reg::ARG0) & ai.mask,
                 r1 = m.reg(Reg::ARG1) & ai.mask,
                 r2 = m.reg(Reg::ARG2) & ai.mask;
  const int ws = ai.ws;
  Thread &t = cur();

  switch (num) {
  // sigaction(sig, act, oact, trampoline): struct sigaction of Darwin
  case guest::Call::SIG_ACTION: {
    int sig = (int)r0;

    // also a query, as xnu
    if (sig <= 0 || sig >= SIGNAL_COUNT || sig == D_KILL || sig == D_STOP) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    uint8_t b[16] = {};

    if (r2) {
      // The flags as xnu reports them: not SA_RESETHAND, and SA_NOCLDSTOP and
      // SA_NOCLDWAIT of the process for SIGCHLD only.
      uint32_t fl = act[sig].flags &
                    (D_SA_ONSTACK | D_SA_RESTART | D_SA_NODEFER | D_SA_SIGINFO);

      if (sig == D_CHLD)
        fl |= chldFlags;

      memcpy(b, &act[sig].handler, ws);
      memcpy(b + ws, &act[sig].mask, 4);
      memcpy(b + ws + 4, &fl, 4);

      if (!mem.store(r2, b, ws + 8)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }
    }

    if (r1) {
      if (!mem.read(r1, b, ws + 8)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      Action a;
      memcpy(&a.handler, b, ws);
      memcpy(&a.mask, b + ws, 4);
      memcpy(&a.flags, b + ws + 4, 4);
      a.mask &= ~Unblockable;
      act[sig] = a;

      if (a.handler > 1)
        tramp = m.mem().stripPointer(m.reg(Reg::ARG3) & ai.mask);

      if (sig == D_CHLD) { // SIG_IGN implies SA_NOCLDWAIT
        chldFlags =
            (a.flags & D_SA_NOCLDSTOP) |
            (a.flags & D_SA_NOCLDWAIT || a.handler == 1 ? D_SA_NOCLDWAIT : 0);
      }

      // discards what is pending
      if (discarded(sig) || (sig == D_CONT && a.handler == 0)) {
        procPending &= ~bit(sig);

        for (auto &kv : threads)
          kv.second.pending &= ~bit(sig);
      }

      setHostAction(sig);
    }

    m.setRet(0);
    return;
  }

  case guest::Call::SIG_PROC_MASK:
  // (how, set, oset): SIG_BLOCK 1, SIG_UNBLOCK 2, SIG_SETMASK 3
  case guest::Call::PTHREAD_SIG_MASK: {
    uint32_t old = t.mask, s = 0;

    if (r1) {
      if (!mem.read(r1, &s, 4)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      if (r0 == 1) {
        t.mask |= s;
      } else if (r0 == 2) {
        t.mask &= ~s;
      } else if (r0 == 3) {
        t.mask = s;
      } else {
        m.setRet(-darwin::INVALID_ARGUMENT);
        return;
      }

      t.mask &= ~Unblockable;
    }

    if (r2)
      mem.store(r2, &old, 4); // Darwin ignores a failure

    if (t.mask != old) {
      masksChanged();
      // a signal that is no longer blocked arrives before the call returns
      t.sync = true;
    }

    m.setRet(0);
    return;
  }

  case guest::Call::SIG_PENDING: { // sigpending(set)
    uint32_t s = procPending | t.pending;

    collectHost();
    s = procPending | t.pending;
    m.setRet(mem.store(r0, &s, 4) ? 0 : -darwin::BAD_ADDRESS);
    return;
  }

  // kill(pid, sig): the own process, or another one on the host
  case guest::Call::KILL: {
    int32_t pid = (int32_t)r0;
    int sig = (int)r1;

    if (sig < 0 || sig >= SIGNAL_COUNT) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    // 0 and -1 (the process group, every process) only reach this process.
    if (pid == getpid() || pid == 0 || pid == -1) {
      if (sig) {
        Info i;
        i.pid = getpid();
        i.uid = getuid();
        raiseProc(sig, i);
        t.sync = true;
      }

      m.setRet(0);
      return;
    }

    int hs = toHost(sig);

    if (sig && !hs) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    m.setRet(kill(pid, hs) == 0 ? 0 : -processError(errno));
    return;
  }

  case guest::Call::PTHREAD_KILL: { // pthread_kill(thread number, sig)
    int sig = (int)r1;

    if (sig < 0 || sig >= SIGNAL_COUNT) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (sig) {
      auto it = threads.find(r0);

      if (it == threads.end()) { // it has just ended
        m.setRet(-darwin::NO_PROCESS);
        return;
      }

      Info i;
      i.pid = getpid();
      i.uid = getuid();
      Thread &to = it->second;
      const bool pending = to.pending & bit(sig);
      raiseThread(to, sig, i);

      if (&to == &t) {
        t.sync = true;
      } else {
        std::lock_guard<std::mutex> l(tmu);
        startWatcher();
        kickIds.insert(r0);

        if (!pending)
          urgent = true;

        wake();
      }
    }

    m.setRet(0);
    return;
  }

  // sigreturn(uc): runLoopPoint or threadPoint restores the registers
  case guest::Call::SIG_RETURN:
    t.returnUc = r0;
    return;

  // sigaltstack(ss, oss): stack_t of Darwin (ss_sp, ss_size, ss_flags)
  case guest::Call::SIG_ALT_STACK: {
    uint64_t sp = m.reg(Reg::SP) & ai.mask;
    bool onAlt =
        t.altSize && !(t.altFlags & D_SS_DISABLE) && sp - t.altSp < t.altSize;
    uint8_t b[24] = {};

    if (r1) {
      uint32_t fl = t.altFlags | (onAlt ? D_SS_ONSTACK : 0);
      memcpy(b, &t.altSp, ws);
      memcpy(b + ws, &t.altSize, ws);
      memcpy(b + 2 * ws, &fl, 4);

      if (!mem.store(r1, b, 2 * ws + 4)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }
    }

    if (r0) {
      uint64_t ssp = 0, size = 0;
      uint32_t fl = 0;

      if (!mem.read(r0, b, 2 * ws + 4)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      memcpy(&ssp, b, ws);
      memcpy(&size, b + ws, ws);
      memcpy(&fl, b + 2 * ws, 4);

      if (onAlt) {
        m.setRet(-darwin::NOT_PERMITTED);
        return;
      }

      if (fl & ~(uint32_t)D_SS_DISABLE) {
        m.setRet(-darwin::INVALID_ARGUMENT);
        return;
      }

      if (!(fl & D_SS_DISABLE) && size < D_MINSIGSTKSZ) {
        m.setRet(-darwin::NO_MEMORY);
        return;
      }

      t.altSp = ssp;
      t.altSize = size;
      t.altFlags = fl;
    }

    m.setRet(0);
    return;
  }

  case guest::Call::SET_ITIMER:
  // (which, new, old) and (which, cur): ITIMER_REAL, ITIMER_VIRTUAL,
  // ITIMER_PROF
  case guest::Call::GET_ITIMER: {
    if (r0 > 2) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    // ITIMER_VIRTUAL counts the user time of the program, ITIMER_PROF its user
    // and system time. struct itimerval: it_interval, it_value; struct timeval:
    // tv_sec (a word), tv_usec (4 bytes).
    const uint64_t tv = ws == 8 ? 16 : 8;
    uint64_t outAddr = num == guest::Call::GET_ITIMER ? r1 : r2;
    std::lock_guard<std::mutex> l(tmu);

    if (r0 != 0)
      useCpuTime(m.cpu().hostPid());

    double &at = r0 ? cpuAt[r0 - 1] : timerAt;
    double &interval = r0 ? cpuInterval[r0 - 1] : timerInterval;
    const double clock = r0 ? cpuNow(r0 == 1) : now();

    if (outAddr) {
      double left = at > 0 ? std::max(at - clock, 1e-6) : 0;
      uint8_t b[32] = {};
      uint64_t isec = (uint64_t)interval, lsec = (uint64_t)left;
      uint32_t iu = (uint32_t)((interval - isec) * 1e6),
               lu = (uint32_t)((left - lsec) * 1e6);
      memcpy(b, &isec, ws);
      memcpy(b + ws, &iu, 4);
      memcpy(b + tv, &lsec, ws);
      memcpy(b + tv + ws, &lu, 4);

      if (!mem.store(outAddr, b, 2 * tv)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }
    }

    if (num == guest::Call::SET_ITIMER && r1) {
      uint8_t b[32] = {};

      if (!mem.read(r1, b, 2 * tv)) {
        m.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      int64_t isec = 0, vsec = 0;
      uint32_t iu, vu;
      memcpy(&isec, b, ws);
      memcpy(&iu, b + ws, 4);
      memcpy(&vsec, b + tv, ws);
      memcpy(&vu, b + tv + ws, 4);

      if (ws == 4) {
        isec = (int32_t)isec;
        vsec = (int32_t)vsec;
      }

      if (isec < 0 || vsec < 0 || iu >= 1000000 || vu >= 1000000) {
        m.setRet(-darwin::INVALID_ARGUMENT);
        return;
      }

      double value = vsec + vu / 1e6;
      interval = isec + iu / 1e6;
      at = value > 0 ? clock + value : 0;

      if (at > 0)
        startWatcher();

      wake();
      // the signal of a timer that fired before this call arrives before it
      // returns
      t.sync = true;
    }

    m.setRet(0);
    return;
  }

  // sigsuspend(mask): -EINTR after a handler, 1: nothing arrived, ask again
  case guest::Call::SIG_SUSPEND:
    sysSigsuspend(t, (uint32_t)r0);
    return;

  case guest::Call::SIG_WAIT:
    sysSigwait(t, (uint32_t)r0);
    return;
  }
}

// Before a thread call: a new thread starts with the mask of its creator.
void Signals::threadCall(uint64_t num, uint64_t r0) {
  const ArchInfo &ai = m.arch();

  if (num == guest::Call::THREAD_CREATE) {
    uint64_t id = m.mem().readWord(r0 + 5 * ai.ws, ai.ws);
    const uint32_t mask = cur().mask;

    // Real threads: the number can be the one of a thread whose end the loader
    // has not seen yet.
    threadGone(id);
    threads[id].mask = mask;
    masksChanged();
  }
}

void Signals::threadGone(uint64_t id) {
  auto it = threads.find(id);

  if (it != threads.end()) {
    for (Frame &f : it->second.frames)
      m.cpu().contextFree(f.ctx);

    threads.erase(it);
    masksChanged();
  }

  std::lock_guard<std::mutex> l(tmu);
  kickIds.erase(id);
}

// ---- Blocking host calls and waits that a signal interrupts ----

// With real threads another thread can install the first handler while this one
// waits. The interrupting signal is not blocked before the timer thread exists
// (hostCallEnd), so its mask need not change then.
void Signals::hostCallBegin() {
  if (!interruptible && !m.cpu().realThreads() && !CallWorkers::onWorker())
    return;

  static std::once_flag once;
  std::call_once(once, [] {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    // without SA_RESTART: the host call fails with EINTR
    sa.sa_handler = onInterrupt;
    sigemptyset(&sa.sa_mask);
    sigaction(interruptSignal(), &sa, nullptr);
  });

  {
    std::lock_guard<std::mutex> l(wmu);
    hostWaiters.push_back({pthread_self(), fdWait});
  }

  inHostCall = true;
  signalInCall = 0;

  if (interruptible) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, interruptSignal());
    pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
  }
}

bool Signals::callInterrupted() const { return signalInCall; }

// The signal stays blocked outside the host call, so that no other call of the
// loader fails with EINTR. One that comes too late waits for the next
// hostCallBegin and does nothing then.
void Signals::hostCallEnd() {
  if (!inHostCall)
    return;

  inHostCall = false;
  std::lock_guard<std::mutex> l(wmu); // no signal is sent meanwhile

  if (interruptible) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, interruptSignal());
    pthread_sigmask(SIG_BLOCK, &s, nullptr);
  }

  for (size_t i = 0; i < hostWaiters.size(); i++) {
    if (pthread_equal(hostWaiters[i].first, pthread_self())) {
      hostWaiters.erase(hostWaiters.begin() + i);
      break;
    }
  }
}

// From the timer thread, whenever it interrupts the CPU and for 10 ms after
// that: a host signal that comes just before the host call blocks is lost.
void Signals::interruptHostCalls() {
  std::lock_guard<std::mutex> l(wmu);

  for (auto &w : hostWaiters)
    pthread_kill(w.first, interruptSignal());
}

Signals::FdWait::FdWait(Signals &signals, const int *fds, size_t n)
    : signals(signals), fds(fds), n(n) {
  std::lock_guard<std::mutex> l(signals.wmu);
  signals.fdWaits.push_back(this);
  fdWait = this;
}

Signals::FdWait::~FdWait() {
  std::lock_guard<std::mutex> l(signals.wmu);
  signals.fdWaits.erase(
      std::find(signals.fdWaits.begin(), signals.fdWaits.end(), this));
  fdWait = nullptr;
}

bool Signals::descriptorClosed() const { return fdWait && fdWait->closed(); }

// A host call that is about to block misses the host signal, so it is repeated
// until all calls on FD have ended. A thread that has not entered its call yet
// sees the mark (blockingCall).
void Signals::closing(int fd) {
  std::unique_lock<std::mutex> l(wmu);
  struct stat st;
  const FdWait::State state =
      !fdWaits.empty() && fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode)
          ? FdWait::PIPE
          : FdWait::OTHER;

  for (FdWait *w : fdWaits)
    if (std::find(w->fds, w->fds + w->n, fd) != w->fds + w->n)
      w->state = state;

  for (;;) {
    bool waiting = false;

    for (auto &w : hostWaiters) {
      if (w.second && w.second->closed() &&
          std::find(w.second->fds, w.second->fds + w.second->n, fd) !=
              w.second->fds + w.second->n) {
        pthread_kill(w.first, interruptSignal());
        waiting = true;
      }
    }

    if (!waiting)
      return;

    l.unlock();
    usleep(100);
    l.lock();
  }
}

void Signals::interruptWaits(bool on) {
  std::lock_guard<std::mutex> l(tmu);

  if (on) {
    startWatcher();
    wake();
  }

  waitsEnd = on;
}

// The first signal that thread T takes now and that interrupts a call: a
// handler, or a default action that ends the program. Signals whose default
// action ignores them, and the stop signals, do not interrupt a call.
int Signals::interruptingSignal(Thread &t) {
  collectHost();
  uint32_t ready = (procPending | t.pending) & ~t.mask;

  for (int sig = 1; sig < SIGNAL_COUNT; sig++) {
    if (!(ready & bit(sig)))
      continue;

    if (sig == D_KILL || act[sig].handler > 1)
      return sig;

    if (act[sig].handler == 0) {
      switch (sig) {
      case D_URG:
      case D_CONT:
      case D_CHLD:
      case D_IO:
      case D_WINCH:
      case D_INFO:
      case D_STOP:
      case D_TSTP:
      case D_TTIN:
      case D_TTOU:
        continue;
      }

      return sig;
    }
  }

  return 0;
}

// Darwin restarts a call that a handler with SA_RESTART interrupted (read,
// write, the socket calls, wait4), except those that always fail with EINTR
// (poll, select, connect, the sleeps). The handler runs before the call
// returns.
int64_t Signals::interruptCall(bool restartable) {
  if (!interruptible)
    return 0;

  Thread &t = cur();
  int sig = interruptingSignal(t);

  if (!sig)
    return 0;

  t.sync = true;
  return restartable && act[sig].handler > 1 && (act[sig].flags & D_SA_RESTART)
             ? -Retry
             : -darwin::INTERRUPTED;
}

void Signals::waitMaskBegin(uint32_t mask) {
  Thread &t = cur();
  t.savedMask = t.mask;
  t.hasSaved = true;
  t.mask = mask & ~Unblockable;
  masksChanged();
}

void Signals::waitMaskEnd() {
  Thread &t = cur();

  if (t.hasSaved) {
    t.mask = t.savedMask;
    t.hasSaved = false;
    masksChanged();
  }
}

// The wait ends, and the signal is delivered when the thread continues, before
// the call returns.
bool Signals::takesSignal(uint64_t id) {
  Thread &t = threads[id];

  if (!interruptingSignal(t))
    return false;

  t.sync = true;
  return true;
}

// The caller holds tmu.
bool Signals::fireTimerLocked() {
  if (timerAt > 0 && now() >= timerAt) {
    Kqueues::noteSignal(D_ALRM); // before hostPending, as in hostArrived
    timerFired(D_ALRM);
    Kqueues::notifyNoted();
    timerAt = timerInterval > 0 ? std::max(timerAt + timerInterval, now()) : 0;
    return true;
  }

  return false;
}

double Signals::nextTimer() {
  std::lock_guard<std::mutex> l(tmu);
  return timerAt;
}

void Signals::fireTimer() {
  std::lock_guard<std::mutex> l(tmu);
  fireTimerLocked();
}

bool Signals::hostSignalsPossible() {
  for (int sig = 1; sig < SIGNAL_COUNT; sig++)
    if (forwarded(sig) && act[sig].handler > 1)
      return true;

  return false;
}

bool Signals::canArrive(uint32_t set) {
  for (int sig = 1; sig < SIGNAL_COUNT; sig++) {
    // The host ignores SIGPIPE, and blocks SIGTTIN and SIGTTOU while the
    // program does.
    if ((set & bit(sig)) && forwarded(sig) && acts(sig) &&
        act[sig].handler != 1 && sig != D_PIPE && sig != D_TTIN &&
        sig != D_TTOU) {
      return true;
    }
  }

  return false;
}

void Signals::waitHost(double seconds, bool signals,
                       const std::function<bool()> &over) {
  std::unique_lock<std::mutex> l(tmu);

  if (!(signals && hostPending.load()) && !over())
    tcv.wait_for(l, std::chrono::duration<double>(seconds));
}

void Signals::wakeWaitHost(const std::function<void()> &change) {
  std::lock_guard<std::mutex> l(tmu);
  change();
  tcv.notify_all();
}
