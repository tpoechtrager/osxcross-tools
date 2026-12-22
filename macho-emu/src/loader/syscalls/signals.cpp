// Signals of the guest, see syscalls/signals.h.
#include "syscalls/signals.h"
#include "core/machine.h"
#include "syscalls/host.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace {
// Darwin's numbers (sys/signal.h of the SDK).
enum DarwinSignal {
  D_HUP = 1, D_INT, D_QUIT, D_ILL, D_TRAP, D_ABRT, D_EMT, D_FPE, D_KILL, D_BUS, D_SEGV, D_SYS, D_PIPE, D_ALRM,
  D_TERM, D_URG, D_STOP, D_TSTP, D_CONT, D_CHLD, D_TTIN, D_TTOU, D_IO, D_XCPU, D_XFSZ, D_VTALRM, D_PROF,
  D_WINCH, D_INFO, D_USR1, D_USR2
};

enum { D_SA_ONSTACK = 1, D_SA_RESTART = 2, D_SA_RESETHAND = 4, D_SA_NODEFER = 16, D_SA_SIGINFO = 64 };
enum { D_SS_ONSTACK = 1, D_SS_DISABLE = 4, D_MINSIGSTKSZ = 32768 };
enum { D_EPERM = 1, D_ESRCH = 3, D_EINTR = 4, D_ENOMEM = 12, D_EFAULT = 14, D_EINVAL = 22 };

#ifndef SIGEMT // Linux has neither SIGEMT nor SIGINFO
#define SIGEMT 0
#endif
#ifndef SIGINFO
#define SIGINFO 0
#endif
const int HOST[32] = {0,       SIGHUP,  SIGINT,  SIGQUIT, SIGILL,    SIGTRAP, SIGABRT,  SIGEMT,
                      SIGFPE,  SIGKILL, SIGBUS,  SIGSEGV, SIGSYS,    SIGPIPE, SIGALRM,  SIGTERM,
                      SIGURG,  SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD,   SIGTTIN, SIGTTOU,  SIGIO,
                      SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGINFO, SIGUSR1, SIGUSR2};

// Signals from the host that reach a handler of the guest. SIGALRM is the time limit of the loader; the faults
// and SIGABRT of the loader are its own.
bool forwarded(int sig) {
  switch (sig) {
    case D_HUP: case D_INT: case D_QUIT: case D_PIPE: case D_TERM: case D_URG: case D_CHLD: case D_IO:
    case D_XCPU: case D_XFSZ: case D_VTALRM: case D_PROF: case D_WINCH: case D_USR1: case D_USR2:
      return true;
  }

  return false;
}

const uint32_t UNBLOCKABLE = 1u << (D_KILL - 1) | 1u << (D_STOP - 1);

uint32_t bit(int sig) {
  return 1u << (sig - 1);
}

Signals* instance; // for the handler of host signals

// The host signal that interrupts a loader thread in a blocking host call. The guest never sees it.
int interruptSignal() {
#ifdef SIGRTMIN
  return SIGRTMIN + 3;
#else
  return SIGEMT;
#endif
}

void onInterrupt(int) {}

thread_local bool inHostCall; // this loader thread is between hostCallBegin and hostCallEnd

// -NetRetry of net.cpp: the runtime repeats the call.
const int64_t RETRY = 0x4000;

// Darwin's layouts (64-bit / 32-bit guests).
struct Layout {
  uint64_t infoSize, infoAddr, infoValue;
  uint64_t ucSize, ucStack, ucLink, ucMcsize, ucMcontext;
  uint64_t mcSize, ssOff;
  int nregs;
};

const Layout& layout(const ArchInfo& ai) {
  static const Layout a64 = {104, 24, 32, 56, 8, 32, 40, 48, 816, 16, 34};
  static const Layout a64_32 = {64, 24, 28, 32, 8, 20, 24, 28, 816, 16, 34};
  static const Layout x64 = {104, 24, 32, 56, 8, 32, 40, 48, 712, 16, 21};
  static const Layout a32 = {64, 24, 28, 32, 8, 20, 24, 28, 340, 12, 17};
  return ai.x86 ? x64 : ai.a64 ? (ai.ws == 8 ? a64 : a64_32) : a32;
}

void put(std::vector<uint8_t>& b, uint64_t off, uint64_t v, int n) {
  memcpy(&b[off], &v, n);
}

uint64_t get(const std::vector<uint8_t>& b, uint64_t off, int n) {
  uint64_t v = 0;
  memcpy(&v, &b[off], n);
  return v;
}

void onHostSignal(int hs, siginfo_t* si, void*) {
  int saved = errno;
  int sig = Signals::fromHost(hs);

  if (sig && instance) {
    instance->hostArrived(sig, si);
  }

  errno = saved;
}
} // namespace

int Signals::toHost(int sig) {
  return sig > 0 && sig < 32 ? HOST[sig] : 0;
}

int Signals::fromHost(int hs) {
  for (int i = 1; i < 32; i++) {
    if (HOST[i] == hs) {
      return i;
    }
  }

  return 0;
}

// The status word of wait with Darwin's signal numbers and its encoding of a continued child. A host signal without
// a Darwin number (SIGSTKFLT, SIGPWR, the real-time signals) keeps its number.
int Signals::darwinStatus(int st) {
  auto darwin = [](int hs) {
    int d = fromHost(hs);
    return d ? d : hs;
  };

  if (WIFSIGNALED(st)) {
    return darwin(WTERMSIG(st)) | (WCOREDUMP(st) ? 0x80 : 0);
  }

  if (WIFSTOPPED(st)) {
    return darwin(WSTOPSIG(st)) << 8 | 0x7f;
  }

  if (WIFCONTINUED(st)) {
    return D_CONT << 8 | 0x7f;
  }

  return st;
}

bool Signals::isCall(uint64_t num) {
  switch (num) {
    case guest::Call::Kill:
    case guest::Call::SigAction:
    case guest::Call::SigProcMask:
    case guest::Call::SigPending:
    case guest::Call::SigAltStack:
    case guest::Call::SetITimer:
    case guest::Call::GetITimer:
    case guest::Call::SigSuspend:
    case guest::Call::SigReturn:
    case guest::Call::PthreadKill:
    case guest::Call::PthreadSigMask:
      return true;
  }

  return false;
}

Signals::~Signals() {
  if (watcher.joinable()) {
    if (watcherPid == getpid()) {
      {
        std::lock_guard<std::mutex> l(tmu);
        quit = true;
      }

      wake();
      watcher.join();
    } else {
      watcher.detach(); // a fork: the thread is the parent's
    }
  }

  if (instance == this) {
    instance = nullptr;
  }

  for (auto& kv : threads) {
    for (Frame& f : kv.second.frames) {
      if (m.cpu_) {
        m.cpu_->contextFree(f.ctx);
      }
    }
  }

  for (int fd : wakeFd) {
    if (fd >= 0) {
      close(fd);
    }
  }
}

uint64_t Signals::curId() {
  return m.sched.currentId();
}

Signals::Thread& Signals::cur() {
  return threads[curId()];
}

double Signals::now() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9 + m.sched.virtualSkew();
}

bool Signals::inLibc(uint64_t pc) {
  return m.sched.inLibc(pc);
}

// Whether a signal from outside may interrupt the thread at PC: outside the C library, or where a system call
// that waits returns (a futex wait, wait4), as Darwin interrupts such calls too. Not after sigsuspend: its
// handler runs before the call returns -EINTR (and a run after a result of 1 would leave it waiting). Elsewhere in the C
// library the handler could find its locks held.
bool Signals::asyncOk(uint64_t pc) {
  const ArchInfo& ai = m.arch();
  uint64_t num = 0;

  if (!inLibc(pc)) {
    return true;
  }

  if (ai.x86) { // movl $num, %eax; movq %rcx, %r10; syscall
    uint8_t b[10];

    if (!m.mem().read(pc - 10, b, 10) || b[0] != 0xb8 || b[8] != 0x0f || b[9] != 0x05) {
      return false;
    }

    num = b[1] | b[2] << 8 | b[3] << 16 | (uint64_t)b[4] << 24;
  } else {
    uint32_t insn = 0;

    if ((pc & 1) || !m.mem().read((pc & ~1ull) - 4, &insn, 4) || insn != (ai.a64 ? 0xd4001001u : 0xef000080u)) {
      return false; // not after svc #0x80 (the stubs are ARM code)
    }

    num = m.reg(R_NUM) & 0xffffffff; // the stubs leave the number in x16 or r12
  }

  // A wait that yielded to other green threads is repeated (-NetRetry): the repeated call takes the signal and ends
  // with EINTR, or restarts after the handler.
  if (num == guest::Call::Wait && (int32_t)m.reg(R_RET) == -(int32_t)RETRY) {
    return false;
  }

  return num == guest::Call::FutexWait || num == guest::Call::FutexWaitSig || num == guest::Call::Wait;
}

// Where the system call stub returns to: the caller, which tells whether the call came from the C library.
uint64_t Signals::returnAddress() {
  if (m.arch().x86) {
    uint64_t r = 0;
    m.mem().read(m.reg(R_SP), &r, 8);
    return r;
  }

  return m.reg(R_LR);
}

// ---- The thread that fires the timer and interrupts the CPU ----

// Darwin gives si_code 0 for kill, and for SIGCHLD the CLD_ codes (the same numbers as on Linux) with the status of the
// child: the exit status, or the signal number of Darwin.
void Signals::hostArrived(int sig, const siginfo_t* si) {
  HostInfo& h = hostInfo[sig];
  int status = si->si_status;

  if (sig == D_CHLD && si->si_code != CLD_EXITED) {
    int d = fromHost(status);
    status = d ? d : status;
  }

  h.code = sig == D_CHLD ? si->si_code : 0;
  h.pid = si->si_pid;
  h.uid = si->si_uid;
  h.status = status;
  Kqueues::noteSignal(sig); // before hostPending: a kevent that takes the signal must also see the count
  hostPending.fetch_or(bit(sig));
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
  if (watcher.joinable() && watcherPid == getpid()) {
    return;
  }

  if (watcher.joinable()) { // the child of a fork: the timer is not inherited
    watcher.detach();
    timerAt = 0;
    std::lock_guard<std::mutex> l(wmu);
    hostWaiters.clear();
  }

  interruptible = true;

  if (wakeFd[0] < 0) {
    if (pipe(wakeFd) != 0) {
      throw Fail(EXIT_INTERNAL, "pipe failed");
    }

    for (int fd : wakeFd) {
      fcntl(fd, F_SETFD, FD_CLOEXEC);
      fcntl(fd, F_SETFL, O_NONBLOCK);
    }
  }

  instance = this;
  watcherPid = getpid();
  quit = false;
  watcher = std::thread([this] { watch(); });
}

// Wakes up for the timer, a signal of the host or a retry, and interrupts the CPU so that the loader gets the
// thread. An interruption can be lost (Unicorn forgets a stop that comes just before it starts): while signals
// from outside wait to be taken, the thread tries again every millisecond.
void Signals::watch() {
  std::unique_lock<std::mutex> l(tmu);
  int again = 0; // host calls to interrupt again: a host signal can come just before the call blocks

  while (!quit) {
    bool kick = retry || hostPending.load() != 0;
    retry = false;

    Kqueues::notifyNoted();

    if (fireTimerLocked()) {
      kick = true;
    }

    if (kick) {
      stopped = true;
      m.cpu().kick();
      interruptHostCalls();
      again = 10;
      tcv.notify_all();
    } else if (again > 0) {
      again--;
      interruptHostCalls();
    }

    double wait = 1.0;

    if (timerAt > 0) {
      wait = std::min(wait, timerAt - now());
    }

    if (kick || again > 0) {
      wait = std::min(wait, 0.001);
    }

    l.unlock();
    pollfd p = {wakeFd[0], POLLIN, 0};
    int ms = wait > 0 ? (int)(wait * 1000) + 1 : 0;
    poll(&p, 1, ms);
    char buf[64];

    while (read(wakeFd[0], buf, sizeof buf) > 0) {
    }

    l.lock();
  }
}

void Signals::setHostAction(int sig) {
  int hs = toHost(sig);

  if (!hs || !forwarded(sig)) {
    return;
  }

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sigfillset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_SIGINFO;

  // An ignored signal, or one whose default is to ignore it, still counts for a kqueue (watchSignal); collectHost
  // drops it again.
  bool counted = kqWatched & bit(sig) && sig != D_PIPE &&
                 (act[sig].handler == 1 ||
                  (act[sig].handler == 0 && (sig == D_URG || sig == D_CHLD || sig == D_IO || sig == D_WINCH)));

  if (counted) {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  } else if (sig == D_PIPE) {
    sa.sa_handler = SIG_IGN; // main(): a write to a closed pipe fails with EPIPE; sigpipe() sends the signal
  } else if (act[sig].handler == 0) {
    sa.sa_handler = SIG_DFL;
  } else if (act[sig].handler == 1) {
    sa.sa_handler = SIG_IGN;
  } else {
    startWatcher();
    sa.sa_sigaction = onHostSignal;
  }

  sigaction(hs, &sa, nullptr);
}

void Signals::watchSignal(int sig) {
  if (sig > 0 && sig < NSIG_D && !(kqWatched & bit(sig))) {
    kqWatched |= bit(sig);
    setHostAction(sig);
  }
}

void Signals::collectHost() {
  uint32_t b = hostPending.exchange(0);

  for (int s = 1; s < NSIG_D; s++) {
    if (b & bit(s) && act[s].handler != 1) {
      procPending |= bit(s);
      procInfo[s] = Info();
      procInfo[s].code = hostInfo[s].code;
      procInfo[s].pid = hostInfo[s].pid;
      procInfo[s].uid = hostInfo[s].uid;
      procInfo[s].status = hostInfo[s].status;
    }
  }
}

void Signals::raiseProc(int sig, const Info& i) {
  Kqueues::noteSignal(sig); // Darwin counts signals sent to the process, even blocked or ignored ones
  Kqueues::notify();

  if (act[sig].handler == 1 && sig != D_KILL && sig != D_STOP) {
    return; // ignored signals are discarded
  }

  procPending |= bit(sig);
  procInfo[sig] = i;
}

// A write to a pipe or socket that nothing reads: the loader ignores SIGPIPE itself, so the calls fail with EPIPE
// and this sends the signal that Darwin's kernel sends.
void Signals::sigpipe() {
  Thread& t = cur();
  Info i;
  i.pid = getpid();
  i.uid = getuid();
  raiseThread(t, D_PIPE, i);
  t.sync = true;
}

void Signals::raiseThread(Thread& t, int sig, const Info& i) {
  if (act[sig].handler == 1 && sig != D_KILL && sig != D_STOP) {
    return;
  }

  t.pending |= bit(sig);
  t.info[sig] = i;
}

// ---- Delivery ----

void Signals::defaultAction(int sig) {
  switch (sig) {
    case D_URG: case D_CONT: case D_CHLD: case D_IO: case D_WINCH: case D_INFO:
      return;

    case D_STOP: case D_TSTP: case D_TTIN: case D_TTOU:
      kill(getpid(), SIGSTOP);
      return;

    case D_ABRT: // as abort() without a handler: exit status 134
      m.exitStatus = EXIT_ABORT;
      m.cpu().stop();
      return;
  }

  // The loader ends by the signal itself, so that a waiting parent sees it. No core file of the loader.
  fflush(nullptr);
  m.shutdown();
  int hs = toHost(sig);

  if (hs) {
    rlimit r = {0, 0};
    setrlimit(RLIMIT_CORE, &r);
    signal(hs, SIG_DFL);
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, hs);
    pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
    kill(getpid(), hs);
  }

  _exit(128 + sig);
}

// Delivers the first pending signal that the thread does not block. ASYNC: the thread was interrupted from
// outside; at a PC where asyncOk refuses, the signal waits (retry) and the thread is interrupted again later.
bool Signals::deliverPending(Thread& t, bool async, uint64_t pc) {
  for (;;) {
    uint32_t ready = (procPending | t.pending) & ~t.mask;

    if (!ready) {
      return false;
    }

    if (async && !asyncOk(pc)) {
      std::lock_guard<std::mutex> l(tmu);
      retry = true;
      startWatcher();
      wake();
      return false;
    }

    int sig = __builtin_ctz(ready) + 1;
    Info i;

    if (t.pending & bit(sig)) {
      i = t.info[sig];
      t.pending &= ~bit(sig);
    } else {
      i = procInfo[sig];
      procPending &= ~bit(sig);
    }

    if (sig == D_KILL || sig == D_STOP || act[sig].handler == 0) {
      defaultAction(sig);

      if (m.exitStatus >= 0) {
        return false;
      }

      continue;
    }

    if (act[sig].handler == 1) {
      continue;
    }

    return deliver(t, sig, i);
  }
}

// The frame: siginfo_t, ucontext_t and the mcontext below the stack pointer (or at the top of the alternate
// stack), each 16 byte aligned. The handler gets them as on Darwin: handler(sig, info, uc).
bool Signals::deliver(Thread& t, int sig, const Info& i) {
  const ArchInfo& ai = m.arch();
  const Layout& L = layout(ai);
  Cpu& c = m.cpu();
  const Action a = act[sig];
  const int ws = ai.ws;
  std::vector<uint64_t> st = c.threadState();
  uint64_t sp = c.reg(R_SP) & ai.mask;
  bool altOn = t.altSize && !(t.altFlags & D_SS_DISABLE);
  bool onAlt = altOn && sp - t.altSp < t.altSize;
  uint64_t top = sp - 128; // the red zone of x86_64 and arm64

  if ((a.flags & D_SA_ONSTACK) && altOn && !onAlt) {
    top = t.altSp + t.altSize;
    onAlt = true;
  }

  uint64_t mc = (top - L.mcSize) & ~15ull;
  uint64_t uc = (mc - L.ucSize) & ~15ull;
  uint64_t info = (uc - L.infoSize) & ~15ull;
  std::vector<uint8_t> bi(L.infoSize), bu(L.ucSize), bm(L.mcSize);

  put(bi, 0, sig, 4);
  put(bi, 8, i.code, 4);
  put(bi, 12, i.pid, 4);
  put(bi, 16, i.uid, 4);
  put(bi, 20, i.status, 4);
  put(bi, L.infoAddr, i.addr, ws);
  put(bi, L.infoValue, i.value, ws);

  uint32_t saved = t.hasSaved ? t.savedMask : t.mask;
  t.hasSaved = false;
  put(bu, 0, onAlt, 4);
  put(bu, 4, saved, 4);
  put(bu, L.ucStack, t.altSp, ws);
  put(bu, L.ucStack + ws, t.altSize, ws);
  put(bu, L.ucStack + 2 * ws, t.altFlags | (onAlt ? D_SS_ONSTACK : 0), 4);
  put(bu, L.ucMcsize, L.mcSize, ws);
  put(bu, L.ucMcontext, mc, ws);

  // The exception state: the fault address in far (arm64: __far at 0; ARM: __far at 8; x86_64: __faultvaddr at 8).
  if (sig == D_SEGV || sig == D_BUS) {
    put(bm, ai.a64 ? 0 : 8, i.addr, ai.a64 || ai.x86 ? 8 : 4);
  }

  for (int r = 0; r < L.nregs; r++) {
    if (ai.a64) {
      put(bm, L.ssOff + 8 * r, st[r], r == 33 ? 4 : 8); // cpsr is 4 bytes
    } else {
      put(bm, L.ssOff + (ai.x86 ? 8 : 4) * r, st[r], ai.x86 ? 8 : 4);
    }
  }

  if (!c.write(info, bi.data(), bi.size()) || !c.write(uc, bu.data(), bu.size()) ||
      !c.write(mc, bm.data(), bm.size())) {
    throw Fail(EXIT_WRITE_FAULT, fmt("cannot write the frame of signal %d below 0x%llx, ", sig,
                                     (unsigned long long)top) + m.where());
  }

  Frame f = {uc, c.contextSave()};
  t.frames.push_back(f);

  if (t.frames.size() > 64) { // handlers left with longjmp: their frames are gone
    c.contextFree(t.frames.front().ctx);
    t.frames.erase(t.frames.begin());
  }

  t.mask = (saved | a.mask | (a.flags & D_SA_NODEFER ? 0 : bit(sig))) & ~UNBLOCKABLE;

  if (a.flags & D_SA_RESETHAND) {
    act[sig] = Action();
    setHostAction(sig);
  }

  c.setReg(R_PC, tramp);
  c.setReg(R_A0, a.handler);
  c.setReg(R_A1, sig);
  c.setReg(R_A2, info);
  c.setReg(R_A3, uc);
  c.setReg(R_SP, info);
  return true;
}

void Signals::sigreturn(Thread& t) {
  const ArchInfo& ai = m.arch();
  const Layout& L = layout(ai);
  Cpu& c = m.cpu();
  uint64_t uc = t.returnUc;
  t.returnUc = 0;

  for (size_t k = t.frames.size(); k-- > 0;) {
    if (t.frames[k].uc == uc) {
      c.contextRestore(t.frames[k].ctx);

      for (size_t j = k; j < t.frames.size(); j++) {
        c.contextFree(t.frames[j].ctx);
      }

      t.frames.resize(k);
      break;
    }
  }

  std::vector<uint8_t> bu(L.ucSize), bm(L.mcSize);

  if (!c.read(uc, bu.data(), bu.size()) || !c.read(get(bu, L.ucMcontext, ai.ws), bm.data(), bm.size())) {
    throw Fail(EXIT_READ_FAULT, fmt("sigreturn: no context at 0x%llx, ", (unsigned long long)uc) + m.where());
  }

  std::vector<uint64_t> st(L.nregs);

  for (int r = 0; r < L.nregs; r++) {
    if (ai.a64) {
      st[r] = get(bm, L.ssOff + 8 * r, r == 33 ? 4 : 8);
    } else {
      st[r] = get(bm, L.ssOff + (ai.x86 ? 8 : 4) * r, ai.x86 ? 8 : 4);
    }
  }

  c.setThreadState(st);
  t.mask = (uint32_t)get(bu, 4, 4) & ~UNBLOCKABLE;
}

bool Signals::fault(const Fault& f) {
  if (!f.sig) {
    return false;
  }

  Thread& t = cur();
  const Action& a = act[f.sig];

  if ((t.mask & bit(f.sig)) || a.handler <= 1) {
    return false; // Darwin ends a program whose fault is blocked or ignored, too
  }

  Info i;
  i.code = f.sigCode;
  i.addr = f.addr;
  return deliver(t, f.sig, i);
}

void Signals::faultLater(const Fault& f) {
  Thread& t = cur();
  t.hasFault = true;
  t.fault = f;
  stopped = true;
  m.cpu().stop();
}

// A thread other than the current one has a signal that it could take: interrupt the program again soon, until
// the loader gets that thread.
void Signals::checkOthers() {
  uint64_t id = curId();

  for (auto& kv : threads) {
    if (kv.first != id && ((procPending | kv.second.pending) & ~kv.second.mask)) {
      std::lock_guard<std::mutex> l(tmu);
      startWatcher();
      retry = true;
      wake();
      return;
    }
  }
}

bool Signals::runLoopPoint(bool beforeSwitch) {
  bool was = stopped.exchange(false);
  Thread& t = cur();

  if (t.hasFault) {
    t.hasFault = false;
    Fault f = t.fault;

    if (!fault(f)) {
      throw Fail(f.code, f.text + ", " + m.where());
    }

    return true;
  }

  collectHost();

  if (t.returnUc) {
    sigreturn(t);
  }

  bool sync = t.sync;
  t.sync = false;

  // Before the switch the thread may have blocked; the scheduler then sets its result register when it resumes,
  // so only its own signals (raise, kill, an unblocked mask) are delivered here.
  if (sync || !beforeSwitch) {
    deliverPending(t, !sync, m.reg(R_PC));
  }

  if (t.hasSaved) { // sigsuspend without a delivered signal
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  checkOthers();
  return was;
}

void Signals::threadPoint(bool afterCall) {
  Thread& t = cur();
  collectHost();
  bool sync = t.sync;
  t.sync = false;

  if (t.returnUc) { // a signal that the handler left pending arrives now, as after sigprocmask
    sigreturn(t);
    sync = true;
  }

  uint64_t pc = afterCall ? returnAddress() : m.reg(R_PC);
  deliverPending(t, !sync, pc);

  if (t.hasSaved) {
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  checkOthers();
}

// After a system call (Unicorn and green threads): stop the run when the thread has a signal to take now.
void Signals::afterCall() {
  if (m.cpu().realThreads()) {
    return; // threadPoint follows
  }

  Thread& t = cur();
  collectHost();

  bool ready = ((procPending | t.pending) & ~t.mask) != 0;

  if (t.returnUc || t.sync || (ready && !inLibc(returnAddress()))) {
    t.sync = true;
    stopped = true;
    m.cpu().stop();
  }
}

// ---- System calls ----

void Signals::sysSigsuspend(Thread& t, uint32_t mask) {
  t.savedMask = t.mask;
  t.hasSaved = true;
  t.mask = mask & ~UNBLOCKABLE;

  auto ready = [&]() {
    collectHost();
    return ((procPending | t.pending) & ~t.mask) != 0;
  };

  // With one thread under Unicorn, or with real threads, the loader waits here for a signal from outside. Under
  // Unicorn with several threads, the runtime yields and asks again.
  if (!ready() && (!m.sched.multi() || m.cpu().realThreads())) {
    if (!m.cpu().realThreads() && timerAt <= 0 && !watcher.joinable()) {
      t.mask = t.savedMask;
      t.hasSaved = false;
      throw Fail(EXIT_DEADLOCK, "sigsuspend waits for a signal that nothing can send, " + m.where());
    }

    Machine::HostWait unlocked(m); // before tmu: the loader lock is taken while tmu is free
    std::unique_lock<std::mutex> l(tmu);
    double wait = 0.05;

    if (timerAt > 0) {
      wait = std::min(wait, timerAt - now());
    }

    if (wait > 0 && !hostPending.load()) {
      tcv.wait_for(l, std::chrono::duration<double>(wait));
    }
  }

  if (ready()) {
    m.setRet(-D_EINTR); // the handler runs with MASK; its sigreturn restores the mask from before
    t.sync = true;
    return;
  }

  t.mask = t.savedMask;
  t.hasSaved = false;
  m.setRet(1); // nothing yet: ask again
}

void Signals::syscall(uint64_t num) {
  const ArchInfo& ai = m.arch();
  Memory& mem = m.mem();
  const uint64_t r0 = m.reg(R_A0) & ai.mask, r1 = m.reg(R_A1) & ai.mask, r2 = m.reg(R_A2) & ai.mask;
  const int ws = ai.ws;
  Thread& t = cur();

  switch (num) {
    case guest::Call::SigAction: { // sigaction(sig, act, oact, trampoline): struct sigaction of Darwin
      int sig = (int)r0;

      if (sig <= 0 || sig >= NSIG_D || (r1 && (sig == D_KILL || sig == D_STOP))) {
        m.setRet(-D_EINVAL);
        return;
      }

      uint8_t b[16] = {};

      if (r2) {
        memcpy(b, &act[sig].handler, ws);
        memcpy(b + ws, &act[sig].mask, 4);
        memcpy(b + ws + 4, &act[sig].flags, 4);

        if (!mem.write(r2, b, ws + 8)) {
          m.setRet(-D_EFAULT);
          return;
        }
      }

      if (r1) {
        if (!mem.read(r1, b, ws + 8)) {
          m.setRet(-D_EFAULT);
          return;
        }

        Action a;
        memcpy(&a.handler, b, ws);
        memcpy(&a.mask, b + ws, 4);
        memcpy(&a.flags, b + ws + 4, 4);
        a.mask &= ~UNBLOCKABLE;
        act[sig] = a;

        if (a.handler > 1) {
          tramp = m.reg(R_A3) & ai.mask;
        }

        if (a.handler == 1) { // discards what is pending
          procPending &= ~bit(sig);

          for (auto& kv : threads) {
            kv.second.pending &= ~bit(sig);
          }
        }

        setHostAction(sig);
      }

      m.setRet(0);
      return;
    }

    case guest::Call::SigProcMask:
    case guest::Call::PthreadSigMask: { // (how, set, oset): SIG_BLOCK 1, SIG_UNBLOCK 2, SIG_SETMASK 3
      uint32_t old = t.mask, s = 0;

      if (r1) {
        if (!mem.read(r1, &s, 4)) {
          m.setRet(-D_EFAULT);
          return;
        }

        if (r0 == 1) {
          t.mask |= s;
        } else if (r0 == 2) {
          t.mask &= ~s;
        } else if (r0 == 3) {
          t.mask = s;
        } else {
          m.setRet(-D_EINVAL);
          return;
        }

        t.mask &= ~UNBLOCKABLE;
      }

      if (r2 && !mem.write(r2, &old, 4)) {
        m.setRet(-D_EFAULT);
        return;
      }

      if (t.mask != old) {
        t.sync = true; // a signal that is no longer blocked arrives before the call returns
      }

      m.setRet(0);
      return;
    }

    case guest::Call::SigPending: { // sigpending(set)
      uint32_t s = procPending | t.pending;

      collectHost();
      s = procPending | t.pending;
      m.setRet(mem.write(r0, &s, 4) ? 0 : -D_EFAULT);
      return;
    }

    case guest::Call::Kill: { // kill(pid, sig): the own process, or another one on the host
      int32_t pid = (int32_t)r0;
      int sig = (int)r1;

      if (sig < 0 || sig >= NSIG_D) {
        m.setRet(-D_EINVAL);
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
        m.setRet(-D_EINVAL);
        return;
      }

      m.setRet(kill(pid, hs) == 0 ? 0 : -processError(errno));
      return;
    }

    case guest::Call::PthreadKill: { // pthread_kill(thread number, sig)
      int sig = (int)r1;

      if (sig < 0 || sig >= NSIG_D) {
        m.setRet(-D_EINVAL);
        return;
      }

      if (sig) {
        Info i;
        i.pid = getpid();
        i.uid = getuid();
        Thread& to = threads[r0];
        raiseThread(to, sig, i);

        if (&to == &t) {
          t.sync = true;
        } else {
          std::lock_guard<std::mutex> l(tmu);
          startWatcher();
          retry = true;
          wake();
        }
      }

      m.setRet(0);
      return;
    }

    case guest::Call::SigReturn: // sigreturn(uc): runLoopPoint or threadPoint restores the registers
      t.returnUc = r0;
      return;

    case guest::Call::SigAltStack: { // sigaltstack(ss, oss): stack_t of Darwin (ss_sp, ss_size, ss_flags)
      uint64_t sp = m.reg(R_SP) & ai.mask;
      bool onAlt = t.altSize && !(t.altFlags & D_SS_DISABLE) && sp - t.altSp < t.altSize;
      uint8_t b[24] = {};

      if (r1) {
        uint32_t fl = t.altFlags | (onAlt ? D_SS_ONSTACK : 0);
        memcpy(b, &t.altSp, ws);
        memcpy(b + ws, &t.altSize, ws);
        memcpy(b + 2 * ws, &fl, 4);

        if (!mem.write(r1, b, 2 * ws + 4)) {
          m.setRet(-D_EFAULT);
          return;
        }
      }

      if (r0) {
        uint64_t ssp = 0, size = 0;
        uint32_t fl = 0;

        if (!mem.read(r0, b, 2 * ws + 4)) {
          m.setRet(-D_EFAULT);
          return;
        }

        memcpy(&ssp, b, ws);
        memcpy(&size, b + ws, ws);
        memcpy(&fl, b + 2 * ws, 4);

        if (onAlt) {
          m.setRet(-D_EPERM);
          return;
        }

        if (fl & ~(uint32_t)D_SS_DISABLE) {
          m.setRet(-D_EINVAL);
          return;
        }

        if (!(fl & D_SS_DISABLE) && size < D_MINSIGSTKSZ) {
          m.setRet(-D_ENOMEM);
          return;
        }

        t.altSp = ssp;
        t.altSize = size;
        t.altFlags = fl;
      }

      m.setRet(0);
      return;
    }

    case guest::Call::SetITimer:
    case guest::Call::GetITimer: { // (which, new, old) and (which, cur): ITIMER_REAL only
      if (r0 > 2) {
        m.setRet(-D_EINVAL);
        return;
      }

      if (r0 != 0) {
        m.setRet(-darwin::NotSupported); // ITIMER_VIRTUAL and ITIMER_PROF
        return;
      }

      // struct itimerval: it_interval, it_value; struct timeval: tv_sec (a word), tv_usec (4 bytes).
      const uint64_t tv = ws == 8 ? 16 : 8;
      uint64_t outAddr = num == guest::Call::GetITimer ? r1 : r2;
      std::lock_guard<std::mutex> l(tmu);

      if (outAddr) {
        double left = timerAt > 0 ? std::max(timerAt - now(), 1e-6) : 0;
        uint8_t b[32] = {};
        uint64_t isec = (uint64_t)timerInterval, lsec = (uint64_t)left;
        uint32_t iu = (uint32_t)((timerInterval - isec) * 1e6), lu = (uint32_t)((left - lsec) * 1e6);
        memcpy(b, &isec, ws);
        memcpy(b + ws, &iu, 4);
        memcpy(b + tv, &lsec, ws);
        memcpy(b + tv + ws, &lu, 4);

        if (!mem.write(outAddr, b, 2 * tv)) {
          m.setRet(-D_EFAULT);
          return;
        }
      }

      if (num == guest::Call::SetITimer && r1) {
        uint8_t b[32] = {};

        if (!mem.read(r1, b, 2 * tv)) {
          m.setRet(-D_EFAULT);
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
          m.setRet(-D_EINVAL);
          return;
        }

        double value = vsec + vu / 1e6;
        timerInterval = isec + iu / 1e6;
        timerAt = value > 0 ? now() + value : 0;

        if (timerAt > 0) {
          startWatcher();
        }

        wake();
      }

      m.setRet(0);
      return;
    }

    case guest::Call::SigSuspend: // sigsuspend(mask): -EINTR after a handler, 1: nothing arrived, ask again
      sysSigsuspend(t, (uint32_t)r0);
      return;
  }
}

// Before a thread call: a new thread starts with the mask of its creator, an ended thread is forgotten.
void Signals::threadCall(uint64_t num, uint64_t r0) {
  const ArchInfo& ai = m.arch();

  if (num == guest::Call::ThreadCreate) {
    uint64_t id = m.mem().readWord(r0 + 5 * ai.ws, ai.ws);
    Thread nt;
    nt.mask = cur().mask;
    threads[id] = nt;
  } else if (num == guest::Call::ThreadExit) {
    auto it = threads.find(curId());

    if (it != threads.end()) {
      for (Frame& f : it->second.frames) {
        m.cpu().contextFree(f.ctx);
      }

      threads.erase(it);
    }
  }
}

// ---- Blocking host calls and waits that a signal interrupts ----

void Signals::hostCallBegin() {
  if (!interruptible) {
    return;
  }

  static std::once_flag once;
  std::call_once(once, [] {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = onInterrupt; // without SA_RESTART: the host call fails with EINTR
    sigemptyset(&sa.sa_mask);
    sigaction(interruptSignal(), &sa, nullptr);
  });

  {
    std::lock_guard<std::mutex> l(wmu);
    hostWaiters.push_back(pthread_self());
  }

  inHostCall = true;
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, interruptSignal());
  pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
}

// The signal stays blocked outside the host call, so that no other call of the loader fails with EINTR. One that
// comes too late waits for the next hostCallBegin and does nothing then.
void Signals::hostCallEnd() {
  if (!inHostCall) {
    return;
  }

  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, interruptSignal());
  pthread_sigmask(SIG_BLOCK, &s, nullptr);
  inHostCall = false;
  std::lock_guard<std::mutex> l(wmu);

  for (size_t i = 0; i < hostWaiters.size(); i++) {
    if (pthread_equal(hostWaiters[i], pthread_self())) {
      hostWaiters.erase(hostWaiters.begin() + i);
      break;
    }
  }
}

// From the timer thread, whenever it interrupts the CPU and for 10 ms after that: a host signal that comes just
// before the host call blocks is lost.
void Signals::interruptHostCalls() {
  std::lock_guard<std::mutex> l(wmu);

  for (pthread_t th : hostWaiters) {
    pthread_kill(th, interruptSignal());
  }
}

// The first signal that thread T takes now and that interrupts a call: a handler, or a default action that ends
// the program. Signals whose default action ignores them, and the stop signals, do not interrupt a call.
int Signals::interruptingSignal(Thread& t) {
  collectHost();
  uint32_t ready = (procPending | t.pending) & ~t.mask;

  for (int sig = 1; sig < NSIG_D; sig++) {
    if (!(ready & bit(sig))) {
      continue;
    }

    if (sig == D_KILL || act[sig].handler > 1) {
      return sig;
    }

    if (act[sig].handler == 0) {
      switch (sig) {
        case D_URG: case D_CONT: case D_CHLD: case D_IO: case D_WINCH: case D_INFO:
        case D_STOP: case D_TSTP: case D_TTIN: case D_TTOU:
          continue;
      }

      return sig;
    }
  }

  return 0;
}

// Darwin restarts a call that a handler with SA_RESTART interrupted (read, write, the socket calls, wait4), except
// those that always fail with EINTR (poll, select, connect, the sleeps). The handler runs before the call returns.
int64_t Signals::interruptCall(bool restartable) {
  if (!interruptible) {
    return 0;
  }

  Thread& t = cur();
  int sig = interruptingSignal(t);

  if (!sig) {
    return 0;
  }

  t.sync = true;
  return restartable && act[sig].handler > 1 && (act[sig].flags & D_SA_RESTART) ? -RETRY : -D_EINTR;
}

// The wait ends, and the signal is delivered when the thread continues, before the call returns.
bool Signals::takesSignal(uint64_t id) {
  Thread& t = threads[id];

  if (!interruptingSignal(t)) {
    return false;
  }

  t.sync = true;
  return true;
}

// The caller holds tmu.
bool Signals::fireTimerLocked() {
  if (timerAt > 0 && now() >= timerAt) {
    Kqueues::noteSignal(D_ALRM); // before hostPending, as in hostArrived
    hostPending.fetch_or(bit(D_ALRM));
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
  for (int sig = 1; sig < NSIG_D; sig++) {
    if (forwarded(sig) && act[sig].handler > 1) {
      return true;
    }
  }

  return false;
}

void Signals::waitHost(double seconds) {
  std::unique_lock<std::mutex> l(tmu);

  if (!hostPending.load()) {
    tcv.wait_for(l, std::chrono::duration<double>(seconds));
  }
}
