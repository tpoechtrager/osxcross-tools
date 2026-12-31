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

// The native runner: the program runs on the CPU of the host in a helper
// process
// (native-runner/helper.c). This process keeps the memory of the program (one
// memfd per mapping, mapped here and, through SCM_RIGHTS, into the helper) and
// answers the system calls that the helper traps with seccomp. The registers
// are the slots of the register block of the system call that is running.
#ifdef __linux__
#include <algorithm>
#include <cstddef>
#include <errno.h>
#include <stdio.h>
#include <sched.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <system_error>
#include <thread>
#include "../../../macho-runtime/include/mrun-interface.h"
#include "cpu/cpu.h"
#include "cpu/host-features.h"
#include "support/directories.h"
#include "support/interface.h"
#include "support/own-descriptors.h"
#include "support/process-times.h"
#include "support/terminal-settings.h"

#include "native.h"

namespace native {
// Up to 4 GB: a 64-bit kernel puts the stack and the vdso of the helper there.
const Area Area32 = {Helper32Base, 1ull << 32};
const Area Area64 = {0x4000000000ull, 0x4001000000ull};
const Slots SlotsA32 = {18, 4, 15, 14, 13, 7, 12, {0, 1, 2, 3, 4, 5}, 0};
const Slots SlotsA64 = {34, 8, 32, 30, 31, 29, 16, {0, 1, 2, 3, 4, 5}, 0};

// x86_64: rax, rdi, rsi, rdx, r10, r8, r9, rsp, rcx, r11, rip, rbx, rbp,
// r12-r15, rflags; the role LR is the stack pointer.
const Slots SlotsX86 = {18, 8, 10, 7, 7, 12, 0, {1, 2, 3, 4, 5, 6}, 0};

// i386: eax, ecx, edx, ebx, esi, edi, ebp, esp, eip, eflags.
const Slots SlotsI386 = {10, 4, 8, 7, 7, 6, 0, {1, 2, 3, 4, 5, 6}, 0};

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

static double nowS() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static const char *sigName(int sig) {
  switch (sig) {
  case SIGILL:
    return "SIGILL";
  case SIGSEGV:
    return "SIGSEGV";
  case SIGBUS:
    return "SIGBUS";
  case SIGFPE:
    return "SIGFPE";
  case SIGTRAP:
    return "SIGTRAP";
  case SIGABRT:
    return "SIGABRT";
  case SIGKILL:
    return "SIGKILL";
  case SIGTERM:
    return "SIGTERM";
  case SIGSYS:
    return "SIGSYS";
  default:
    return "a signal";
  }
}

thread_local NativeCpu::Chan *NativeCpu::tc = nullptr;
thread_local std::unique_lock<std::mutex> *NativeCpu::tlk = nullptr;

NativeCpu::NativeCpu(ArchKind arch, const std::vector<std::string> &argv,
                     CpuHandler *h, bool realThreads)
    : handler(h), x86(arch == ARCH_X86_64), i386(arch == ARCH_I386),
      real(realThreads), guestArgv(argv) {
#ifdef __linux__
  if (!real)
    affinity.reset(new RunnerAffinity);
#endif

  if (arch == ARCH_X86_64) {
    slots = &SlotsX86;
    helper = "x86_64";
    area = Area64;
  } else if (arch == ARCH_I386) {
    slots = &SlotsI386;
    helper = "i386";
    area = Area32;
  } else if (arch == ARCH_ARM32) {
    slots = &SlotsA32;
    helper = "arm";
    area = Area32;
  } else {
    slots = &SlotsA64;
    helper = "arm64";
    area = Area64;
  }

  mainChan.regs.assign(slots->nregs, 0);
  chans[mainChan.id] = &mainChan;
  wmask = slots->wsize == 8 ? ~0ull : 0xffffffffull;
  guestWord = arch == ARCH_ARM64_32 ? 4 : slots->wsize;

  if (arch == ARCH_ARM64_32)
    ops.push_back({ADDR32, 0, 0, 0, -1, false, nullptr, false});

  startPatches();
  startCounters();

  // the helper starts now, while the loader parses and maps; run() reports a
  // failure
  try {
    launch();
  } catch (Fail &) {
    setHelper(-1);
  }
}

const Slots *NativeCpu::a64Slots() { return &SlotsA64; }

NativeCpu::~NativeCpu() {
  killHelper();

  if (mainChan.sock >= 0)
    close(mainChan.sock);

  for (auto &e : ops)
    if (e.owned)
      close(e.fd);

  for (auto &kv : regions)
    release(kv.second);
}

uint64_t NativeCpu::regVal(int slot) const {
  return slot >= 0 ? (tc ? tc->regs[slot] : mainChan.regs[slot]) : 0;
}

uint64_t NativeCpu::reg(Reg r) {
  int s = slotOf(r);
  return s < 0 ? 0 : channel().regs[s];
}

void NativeCpu::setReg(Reg r, uint64_t v) {
  int s = slotOf(r);

  if (s >= 0)
    channel().regs[s] = v & wmask;
}

void NativeCpu::stop() {
  // exit or abort of a thread: the program ends, all its threads with it
  if (real) {
    ended = exited = true;
    killHelper(false);
    wakeAll();
    return;
  }

  stopped = true;
}

void NativeCpu::kick() {
  std::lock_guard<std::mutex> l(tidMu);

  if (started)
    signalHelperLocked(SIGALRM); // the helper reports the end of a time slice
}

void NativeCpu::setHelper(pid_t p) {
  std::lock_guard<std::mutex> l(tidMu);
  pid = p;
  terminal::setHelper(p);
}

// The record of the thread ID, or -1 when it has ended.
void NativeCpu::setRecord(uint64_t id, int number) {
  std::lock_guard<std::mutex> l(tidMu);

  if (number < 0)
    records.erase(id);
  else
    records[id] = number;
}

// A signal for the whole helper goes to any of its threads that does not block
// SIGALRM, mostly the first one; a thread that loops on calls that the helper
// serves itself (mrun_fwait) would rarely get it.
void NativeCpu::kickThread(uint64_t id) {
  if (real) {
    std::lock_guard<std::mutex> l(tidMu);
    auto it = records.find(id);

    if (it != records.end()) {
      const int tid =
          (int)__atomic_load_n(&record(it->second)->tid, __ATOMIC_ACQUIRE);

      if (tid && pid > 0 && helperRuns())
        syscall(SYS_tgkill, pid, tid, SIGALRM);
    }

    return;
  }

  kick();
}

// From the timer thread: every thread reports the next interruption, wherever
// it is.
void NativeCpu::newSignal() {
  if (shared) {
    uint32_t *n = lastSignal();

    if (!__atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST))
      __atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST);
  }
}

uint32_t NativeCpu::signalNumber() const {
  return shared ? __atomic_load_n(lastSignal(), __ATOMIC_SEQ_CST) : 0;
}

void NativeCpu::holdSignal(uint64_t id, uint32_t number) {
  if (Chan *ch = real ? findThread(id) : nullptr)
    __atomic_store_n(&record(*ch)->held, number, __ATOMIC_SEQ_CST);
}

// The slots of the register block in the order of Darwin's thread state (see
// Cpu::threadState); -1: not in the block (the helper keeps it in the context).
static int stateSlot(bool x86, bool i386, int i) {
  if (x86) {
    static const int SlotOfState[21] = {0, 11, 8,  3,  1,  2,  12, 7,  5,  6, 4,
                                        9, 13, 14, 15, 16, 10, 17, -1, -1, -1};
    return SlotOfState[i];
  }

  // eax, ebx, ecx, edx, edi, esi, ebp, esp, ss, eflags, eip, cs, ds, es, fs, gs
  if (i386) {
    static const int SlotOfState[16] = {0,  3, 1, 2,  5,  4,  6,  7,
                                        -1, 9, 8, -1, -1, -1, -1, -1};
    return SlotOfState[i];
  }

  return i; // ARM and arm64: the same order
}

std::vector<uint64_t> NativeCpu::threadState() {
  return stateOf(channel().regs);
}

void NativeCpu::setThreadState(const std::vector<uint64_t> &v) {
  changeState(channel().regs, v);
}

std::vector<uint64_t>
NativeCpu::stateOf(const std::vector<uint64_t> &regs) const {
  bool a32 = slots->wsize == 4 && !i386;
  std::vector<uint64_t> v(x86 ? 21 : i386 ? 16 : a32 ? 17 : 34);

  for (size_t i = 0; i < v.size(); i++) {
    int s = stateSlot(x86, i386, (int)i);
    v[i] = s < 0 ? 0 : regs[s];
  }

  if (a32) { // the Thumb bit of the pc is the T bit of the CPSR
    v[16] = (v[16] & ~0x20ull) | (v[15] & 1) << 5;
    v[15] &= ~1ull;
  }

  return v;
}

void NativeCpu::changeState(std::vector<uint64_t> &regs,
                            const std::vector<uint64_t> &v) const {
  bool a32 = slots->wsize == 4 && !i386;

  for (size_t i = 0; i < v.size(); i++) {
    int s = stateSlot(x86, i386, (int)i);

    if (s >= 0)
      regs[s] = v[i] & wmask;
  }

  if (a32 && v.size() > 16)
    regs[15] = (v[15] & ~1ull) | (v[16] >> 5 & 1);
}

// The fault of a TRAP_FAULT message as Darwin reports it: SEGV_ACCERR (a
// protected page) is SIGBUS there.
Fault NativeCpu::faultOf(const Chan &c) {
  int sig = (int)c.fault[0], code = (int)c.fault[1];
  Fault f = {EXIT_INTERNAL,
             std::string("program terminated by ") + sigName(sig)};
  f.addr = c.fault[2] & wmask;
  f.access = (int)c.fault[3];

  switch (sig) {
  case SIGSEGV:
    f.code = EXIT_READ_FAULT;
    f.sig = code == SEGV_ACCERR ? 10 : 11;
    f.sigCode = code == SEGV_ACCERR ? 2 : 1;
    break;

  case SIGBUS:
    f.code = EXIT_READ_FAULT;
    f.sig = 10;
    f.sigCode = code == BUS_ADRALN ? 1 : 2;
    break;

  case SIGILL:
    f.code = EXIT_UNDEFINED;
    f.sig = 4;
    f.sigCode = 1;
    break;

  // FPE_INTDIV 1 -> 7, FPE_INTOVF 2 -> 8, FPE_FLTDIV ... FPE_FLTSUB 3 ... 8 ->
  // 1 ... 6
  case SIGFPE: {
    static const int Map[9] = {0, 7, 8, 1, 2, 3, 4, 5, 6};
    f.code = EXIT_OTHER_EXCEPTION;
    f.sig = 8;
    f.sigCode = code >= 1 && code <= 8 ? Map[code] : 0;
    break;
  }

  case SIGTRAP:
    f.code = EXIT_OTHER_EXCEPTION;
    f.sig = 5;
    f.sigCode = 1;
    break;
  }

  return f;
}

bool NativeCpu::run(uint64_t start, uint64_t, uint64_t timeoutUs,
                    uint64_t count, Fault &fault) {
  // Instruction counts do not exist natively; the time limit does.
  double deadline = timeoutUs ? nowS() + timeoutUs * 1e-6 : 0;
  stopped = false;
  started = true;

  if (pid == -1)
    launch();

  if (count != sliceUs) {
    sliceUs = count;
    ops.push_back({SET_SLICE, count, 0, 0, -1, false, nullptr, false});
  }

  mainChan.regs[slots->pc] = start & wmask;
  pushName();

  try {
    sendBlock(mainChan);

    for (;;) {
      uint64_t kind;

      RecvResult rr = recvBlock(mainChan, deadline, kind);

      if (rr == HELPER_ENDED)
        helperEnded();

      if (rr == TIMED_OUT) {
        killHelper(false);
        return true;
      } // time limit: the caller reports it

      if (kind == TRAP_SLICE_END)
        return true; // the scheduler decides which thread goes on

      if (kind == TRAP_FAULT && fixFault(mainChan)) {
        sendBlock(mainChan);
        continue;
      }

      if (kind == TRAP_FAULT) {
        fault = faultOf(mainChan);
        return false; // the helper waits for the registers of a signal handler
      }

      trapped();

      if (stopped) {
        // the helper waits for the next block; the destructor ends it
        return true;
      }

      sendBlock(mainChan);
    }
  } catch (...) {
    killHelper(false);
    throw;
  }
}

Cpu::Context NativeCpu::contextSave() {
  Ctx *c = new Ctx{channel().regs, 0};

  if (!started) {
    // the start state: slot 0 of the helper, which it takes before the program
    // starts
    return c;
  }

  size_t s = 1;

  while (s < slotUsed.size() && slotUsed[s])
    s++;

  if (s >= 4112) { // NSLOTS in native-runner/helper.c
    delete c;
    throw Fail(EXIT_INTERNAL, "too many thread contexts");
  }

  if (s >= slotUsed.size())
    slotUsed.resize(s + 1);

  slotUsed[s] = true;
  c->slot = (int)s;
  ops.push_back({CTX_SAVE, s, 0, 0, -1, false, nullptr, false});
  return c;
}

void NativeCpu::contextRestore(Context ctx) {
  Ctx *c = static_cast<Ctx *>(ctx);
  channel().regs = c->regs;
  ops.push_back(
      {CTX_RESTORE, (uint64_t)c->slot, 0, 0, -1, false, nullptr, false});
}

void NativeCpu::contextFree(Context ctx) {
  Ctx *c = static_cast<Ctx *>(ctx);

  if (c->slot > 0)
    slotUsed[c->slot] = false;

  delete c;
}

// The instruction that the helper trapped: syscall, int $0x80 or svc.
void NativeCpu::trapped() {
  syncMemory();

  if (x86)
    handler->syscallInsn();
  else if (i386)
    handler->interrupt(0x80);
  else
    handler->interrupt(2);
}

int NativeCpu::slotOf(Reg r) const {
  switch (r) {
  case Reg::PC:
    return slots->pc;
  case Reg::LR:
    return slots->lr;
  case Reg::SP:
    return slots->sp;
  case Reg::FP:
    return slots->fp;
  case Reg::NUMBER:
    return slots->num;
  case Reg::ARG0:
  case Reg::ARG1:
  case Reg::ARG2:
  case Reg::ARG3:
  case Reg::ARG4:
  case Reg::ARG5:
    return slots->a[(int)r - (int)Reg::ARG0];
  case Reg::RESULT:
    return slots->ret;
  default:
    return -1; // CPSR: no slot
  }
}

// The helper names its process (and, by inheritance, its threads) after the
// program: htop and ps show it in the column of the command. The name has 15
// characters at most.
void NativeCpu::pushName() {
  const std::string &p = guestArgv[0];
  std::string name =
      p.substr(p.rfind('/') == std::string::npos ? 0 : p.rfind('/') + 1)
          .substr(0, 15);
  uint64_t w[3] = {};

  memcpy(w, name.data(), name.size());
  ops.push_back({SET_NAME, w[0], w[1], w[2], -1, false, nullptr, false});
}

// The interface number of the helper PATH, -1 if it has none. helper.ld puts it
// at the start of the file.
static long long helperInterface(const std::string &path) {
  char head[4096];
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  const ssize_t n = fd < 0 ? -1 : read(fd, head, sizeof head);

  if (fd >= 0)
    close(fd);

  for (ssize_t i = 0; i + (ssize_t)sizeof(struct mrun_interface) <= n; i++) {
    if (memcmp(head + i, MACHO_RUN_INTERFACE_TAG,
               sizeof MACHO_RUN_INTERFACE_TAG) == 0) {
      uint32_t number;
      memcpy(&number, head + i + offsetof(struct mrun_interface, number),
             sizeof number);
      return number;
    }
  }

  return -1;
}

void NativeCpu::launch() {
  std::string self(4096, 0);
  ssize_t n = readlink("/proc/self/exe", &self[0], self.size() - 1);

  if (n <= 0)
    throw Fail(EXIT_INTERNAL, "cannot find the path of the loader");

  self.resize(n);
  std::string path = machoRunDir + "/build/native-runner/" + helper;

  if (access(path.c_str(), X_OK) != 0) {
    throw Fail(EXIT_BAD_IMAGE,
               "cannot run " + path + " (build it with make native)");
  }

  checkInterface(path, helperInterface(path), "native helper", "make native");

  // the helper keeps this limit: it receives a descriptor for every mapping
  LoaderFdLimit raised;
  int sv[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0)
    throw Fail(EXIT_INTERNAL, "socketpair failed");

  sv[0] = loaderFd(sv[0]);
  sv[1] = loaderFd(sv[1]);

  fflush(stdout);
  fflush(stderr);
  const pid_t child = fork();

  if (child < 0) {
    close(sv[0]);
    close(sv[1]);
    throw Fail(EXIT_INTERNAL, "fork failed");
  }

  if (child == 0) {
    if (sv[1] != 3)
      dup2(sv[1], 3);
    else
      fcntl(3, F_SETFD, 0);

    // The helper does not use them. As a holder of the output pipes it would
    // delay the end of file for the reader until its own exit.
    int nul = open("/dev/null", O_RDWR);

    if (nul > 2) {
      dup2(nul, 0);
      dup2(nul, 1);
      dup2(nul, 2);
    }

    // old kernel: close what can be open
    if (syscall(SYS_close_range, 4, ~0u, 0) != 0)
      for (int fd = 4; fd < 1024; fd++)
        close(fd);

    // ps and htop show the program and its arguments, not the path of the
    // helper (which ignores its argv).
    std::vector<char *> gav;

    for (auto &a : guestArgv)
      gav.push_back(const_cast<char *>(a.c_str()));

    gav.push_back(nullptr);
    execv(path.c_str(), gav.data());

    // too many or too long arguments: the helper does not need them
    if (errno == E2BIG) {
      char *av[] = {const_cast<char *>(path.c_str()), nullptr};
      execv(path.c_str(), av);
    }

    _exit(127);
  }

  setHelper(child);
  close(sv[1]);
  mainChan.sock = sv[0];
}

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

static void cpuRelax() {
#if defined(__x86_64__)
  __builtin_ia32_pause();
#endif
}

void NativeCpu::sendBlock(Chan &ch, bool go) {
  if (!go && ops.empty())
    return;

  ch.running = go;

  if (ch.direct && answerDirect(ch, go && ops.empty()))
    return;

  std::vector<Op> pending;
  pending.swap(ops);

  if (!vforks.empty())
    noteChanges(pending);

  size_t i = 0;
  const size_t chunk = 128;
  // The helper has the hard limit of the loader and cannot go on without a
  // descriptor of the message.
  rlimit limit;
  const size_t fdMax =
      getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_max < 4 * chunk
          ? 8
          : chunk;
  auto withFd = [](const Op &o) {
    return o.kind == MappingOp::MAP_SHARED_PAGES ||
           o.kind == MappingOp::MAP_PRIVATE_PAGES ||
           o.kind == MappingOp::SPAWN || o.kind == MappingOp::REAL_THREADS ||
           o.kind == MappingOp::FORK_LIFE || o.kind == MappingOp::FORK ||
           o.kind == MappingOp::INSN_COUNTS;
  };
  const size_t rb = (size_t)slots->nregs * slots->wsize;
  do {
    size_t k = 0;

    for (size_t n = 0; k < chunk && i + k < pending.size(); k++)
      if (withFd(pending[i + k]) && ++n > fdMax)
        break;

    bool last = i + k >= pending.size();
    std::vector<uint8_t> msg(24 + rb + k * 32);
    // With real threads the helper applies the operations of different messages
    // in the order of the numbers.
    uint64_t hdr[3] = {k, last && go ? 1u : 0u, real && k ? ++opSeq : 0};
    memcpy(msg.data(), hdr, 24);

    storeBlock(&msg[24], ch.regs);

    std::vector<int> fds;

    for (size_t j = 0; j < k; j++) {
      const Op &o = pending[i + j];
      uint64_t w[4] = {o.kind, o.addr, o.size, o.prot};
      memcpy(&msg[24 + rb + j * 32], w, 32);

      if (withFd(o))
        fds.push_back(o.fd);
    }

    iovec iov = {msg.data(), msg.size()};
    msghdr mh;
    memset(&mh, 0, sizeof mh);
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
    std::vector<char> ctl;

    if (!fds.empty()) {
      ctl.assign(CMSG_SPACE(fds.size() * sizeof(int)), 0);
      mh.msg_control = ctl.data();
      mh.msg_controllen = ctl.size();
      cmsghdr *c = CMSG_FIRSTHDR(&mh);
      c->cmsg_level = SOL_SOCKET;
      c->cmsg_type = SCM_RIGHTS;
      c->cmsg_len = CMSG_LEN(fds.size() * sizeof(int));
      memcpy(CMSG_DATA(c), fds.data(), fds.size() * sizeof(int));
    }

    ssize_t r = sendmsg(ch.sock, &mh, MSG_NOSIGNAL);

    if (r < 0 && errno == ETOOMANYREFS) {
      // The descriptors in flight of all processes of the user count against
      // the descriptor limit of the sender. The program may have lowered its
      // limit, and others receive theirs soon.
      LoaderFdLimit raised;
      const double until = nowS() + 10;

      while ((r = sendmsg(ch.sock, &mh, MSG_NOSIGNAL)) < 0 &&
             errno == ETOOMANYREFS && nowS() < until) {
        usleep(1000);
      }

      if (r < 0 && errno == ETOOMANYREFS) {
        throw Fail(EXIT_INTERNAL, "cannot pass a descriptor to the helper: too "
                                  "many in flight for ulimit -n");
      }
    }

    for (size_t j = 0; j < k; j++)
      if (pending[i + j].owned)
        close(pending[i + j].fd);

    if (r < 0) { // the helper died: the next receive reports how
      for (size_t j = k; i + j < pending.size(); j++)
        if (pending[i + j].owned)
          close(pending[i + j].fd);

      return;
    }

    i += k;
  } while (i < pending.size());
}

// Polls of a channel before the loader sleeps in poll(). On an x86_64 PC a
// wake-up costs about 57 us and the polls save it. On the aarch64 phone
// (Dimensity 9000) they only cost: compiling hello.cpp took 1.33 s without and
// 1.53 s with 200 polls, so only x86_64 polls. None with one CPU either, where
// the helper cannot run during them.
static int spinTries() {
  static const int Tries = [] {
#if defined(__x86_64__)
    cpu_set_t set;

    return sched_getaffinity(0, sizeof set, &set) == 0 && CPU_COUNT(&set) > 1
               ? 200
               : 0;
#else
    return 0;
#endif
  }();
  return Tries;
}

// Most calls hold the lock for a few microseconds, and to sleep and wake up
// takes several times that. So the thread first tries again for a while, where
// the loader polls at all.
void NativeCpu::takeLock(std::unique_lock<std::mutex> &l) {
  for (int i = 0; i < spinTries(); i++) {
    if (l.try_lock())
      return;

    for (int j = 0; j < 8; j++)
      cpuRelax();
  }

  l.lock();
}

// Continues the program after a trap and gives up the lock. An answer without
// operations needs no order among the threads, so it is sent without the lock:
// the system call that wakes the program takes most of the time.
void NativeCpu::answer(Chan &ch, std::unique_lock<std::mutex> &l) {
  if (!ops.empty()) {
    sendBlock(ch);
    l.unlock();
    return;
  }

  ch.running = true;
  l.unlock();

  if (!ch.direct || !answerDirect(ch, true))
    sendRegs(ch);
}

void NativeCpu::sendRegs(Chan &ch) {
  const uint64_t hdr[3] = {0, 1, 0};
  std::vector<uint8_t> msg(sizeof hdr + (size_t)slots->nregs * slots->wsize);
  memcpy(msg.data(), hdr, sizeof hdr);
  storeBlock(&msg[sizeof hdr], ch.regs);
  // an error: the next receive reports how the helper ended
  send(ch.sock, msg.data(), msg.size(), MSG_NOSIGNAL);
}

// The program can change its record at any time: only this copy of the
// registers counts.
void NativeCpu::takeDirect(Chan &ch) {
  const DirectAsk *a = directAsk(ch);
  static_assert(
      offsetof(DirectAsk, regs) == DIRECT_ASK - DIRECT_LISTENING &&
          offsetof(DirectAnswer, result) == DIRECT_RESULT - DIRECT_ANSWER &&
          offsetof(DirectAnswer, answered) == DIRECT_ANSWERED - DIRECT_ANSWER &&
          offsetof(DirectAnswer, moved) == DIRECT_MOVED - DIRECT_ANSWER,
      "native-runner/direct-call.h");
  loadBlock(ch.regs, reinterpret_cast<const uint8_t *>(a->regs));
  ch.asked = ch.regs;
  ch.direct = true;
}

bool NativeCpu::answerDirect(Chan &ch, bool last) {
  DirectAnswer *a = directAnswer(ch);
  ch.direct = false;

  if (last) {
    const uint64_t result = ch.regs[slots->ret];
    ch.asked[slots->ret] = result;

    if (ch.regs == ch.asked) {
      uint32_t wait = DIRECT_WAIT;
      a->result = result;
      a->answered++;

      if (__atomic_compare_exchange_n(&a->answer, &wait, DIRECT_DONE, false,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return true;
      }

      a->answered--; // the program waits at the socket by now
    }
  }

  a->moved++;
  __atomic_store_n(&a->answer, DIRECT_SOCKET, __ATOMIC_RELEASE);
  return false;
}

NativeCpu::RecvResult NativeCpu::recvBlock(Chan &ch, double deadline,
                                           uint64_t &kind, bool direct) {
  const size_t rb = (size_t)slots->nregs * slots->wsize;
  uint32_t *listening =
      direct && x86 && spinTries() ? &directAsk(ch)->listening : nullptr;
  std::vector<uint8_t> buf(rb + 48);

  for (;;) {
    int ms = -1;

    if (deadline) {
      double left = deadline - nowS();

      if (left <= 0)
        return TIMED_OUT;

      ms = (int)(left * 1000) + 1;
    }

    // The program usually sends its next system call within a few microseconds.
    // Waking a sleeping process takes several times that.
    ssize_t n = -1;
    bool again = true, called = false;

    if (listening)
      __atomic_store_n(listening, 1, __ATOMIC_RELEASE);

    for (int i = 0; i < spinTries() && again; i++) {
      if (listening) {
        for (int j = 0; j < 8 && !called; j++) {
          called = !__atomic_load_n(listening, __ATOMIC_ACQUIRE);
          cpuRelax();
        }

        if (called)
          break;
      }

      n = ::recv(ch.sock, buf.data(), buf.size(), MSG_DONTWAIT);
      // 0 is the end of the channel, unless the helper has sent its last
      // message and closed the socket while this call looked at the queue (the
      // kernel reports the close but not the message). poll() and a recv
      // without MSG_DONTWAIT below see both.
      again = (n < 0 && errno == EAGAIN) || n == 0;
    }

    // The program and this thread both clear the word: whoever does it first
    // decides how the call comes. If the program was first, it waits for an
    // answer to this call, whatever the last recv has said.
    if (listening && !called &&
        !__atomic_exchange_n(listening, 0, __ATOMIC_ACQ_REL)) {
      called = n <= 0;
    }

    if (called) {
      takeDirect(ch);
      kind = TRAP_SYSCALL;
      memset(ch.fault, 0, sizeof ch.fault);
      return RECEIVED;
    }

    if (again) {
      int pr = waitReadable(ch.sock, ms);

      if (pr < 0 && errno == EINTR)
        continue;

      if (pr == 0)
        continue; // re-check the deadline

      n = pr < 0 ? -1 : ::recv(ch.sock, buf.data(), buf.size(), 0);
    }

    if (n < 0 && errno == EINTR)
      continue;

    if (n != (ssize_t)rb + 48)
      return HELPER_ENDED;

    memcpy(&kind, &buf[rb], 8);
    memcpy(ch.fault, &buf[rb + 8], 32);

    loadBlock(ch.regs, buf.data());
    return RECEIVED;
  }
}

void NativeCpu::loadBlock(std::vector<uint64_t> &regs, const uint8_t *p) const {
  for (int s = 0; s < slots->nregs; s++) {
    if (slots->wsize == 8) {
      memcpy(&regs[s], p + s * 8, 8);
    } else {
      uint32_t v;
      memcpy(&v, p + s * 4, 4);
      regs[s] = v;
    }
  }
}

void NativeCpu::storeBlock(uint8_t *p,
                           const std::vector<uint64_t> &regs) const {
  for (int s = 0; s < slots->nregs; s++) {
    if (slots->wsize == 8) {
      memcpy(p + s * 8, &regs[s], 8);
    } else {
      uint32_t v = (uint32_t)regs[s];
      memcpy(p + s * 4, &v, 4);
    }
  }
}

Fail NativeCpu::helperFailure() {
  const bool forked = lifeFd >= 0;
  killHelper();

  if (forked) // its parent is another helper
    return Fail(EXIT_INTERNAL, "the helper of the forked process ended");

  int st = status;

  if (WIFSIGNALED(st)) {
    int sig = WTERMSIG(st);
    int code = EXIT_INTERNAL, darwinSig = 0;

    switch (sig) {
    case SIGILL:
      code = EXIT_UNDEFINED;
      break;

    case SIGBUS:
      darwinSig = 10;
      // fall through
    case SIGSEGV:
      code = EXIT_READ_FAULT;
      break;

    case SIGFPE:
      darwinSig = 8;
      // fall through
    case SIGTRAP:
      code = EXIT_OTHER_EXCEPTION;
      break;
    }

    return Fail(code, std::string("program terminated by ") + sigName(sig),
                darwinSig);
  }

  int ex = WIFEXITED(st) ? WEXITSTATUS(st) : -1;

  // The helper reports setup failures before it can return a register block.
  enum HelperStatus {
    NO_NEW_PRIVILEGES_FAILED = 122,
    INSTALL_FILTER_FAILED = 123
  };

  if (ex == NO_NEW_PRIVILEGES_FAILED || ex == INSTALL_FILTER_FAILED) {
    return Fail(EXIT_INTERNAL, "the helper cannot install its seccomp filter "
                               "(the kernel needs CONFIG_SECCOMP_FILTER)");
  }

  const int noDescriptorLeft = 117;

  if (ex == noDescriptorLeft) {
    return Fail(EXIT_INTERNAL,
                "the hard limit for open files is too low (ulimit -Hn)");
  }

  enum PtrauthStatus {
    NO_PTRAUTH_INSTRUCTIONS = 118,
    PTRAUTH_KEYS_STUCK = 119
  };

  if (ex == NO_PTRAUTH_INSTRUCTIONS) {
    return Fail(EXIT_BAD_IMAGE, "this CPU lacks the pointer authentication "
                                "instructions of arm64e code (FEAT_PAuth, "
                                "ARMv8.3): use --unicorn");
  }

  if (ex == PTRAUTH_KEYS_STUCK) {
    return Fail(EXIT_BAD_IMAGE,
                "the kernel cannot switch pointer authentication off for "
                "arm64e code (Linux 5.13 "
                "or newer, or booted with arm64.nopauth): use --unicorn");
  }

  return Fail(EXIT_INTERNAL, fmt("the helper ended with status %d", ex));
}

[[noreturn]] void NativeCpu::helperEnded() { throw helperFailure(); }

void NativeCpu::takeHelperTimes(uint64_t &user, uint64_t &system) {
  user += lostUserUs;
  system += lostSystemUs;
  lostUserUs = lostSystemUs = 0;

  if (pid > 0)
    addProcessTimes(pid, user, system);
}

void NativeCpu::killHelper(bool wait) {
  printCounters();

  // The times of a helper that is reaped here go to this process and from there
  // to its parent.
  if (pid > 0 && (lifeFd >= 0 || !wait))
    addProcessTimes(pid, lostUserUs, lostSystemUs);

  if (pid > 0 && lifeFd >= 0) {
    killForkedHelper(wait);
    setHelper(-2);
    return;
  }

  if (pid > 0) {
    const pid_t helperPid = pid;
    kill(helperPid, SIGKILL);
    // ended: a later run() would need a new helper. Before the wait, which
    // frees the pid.
    setHelper(-2);
    int st = 0;

    if (!wait)
      return;

    while (waitpid(helperPid, &st, 0) < 0 && errno == EINTR) {
    }

    status = st;
  }
}

void NativeCpu::shutdown() {
  if (!real) {
    killHelper();
    return;
  }

  // From the exec call, the thread holds the lock already; from main() after an
  // error it does not.
  std::unique_lock<std::mutex> l(lock, std::defer_lock);

  if (!tlk || !tlk->owns_lock())
    l.lock();

  ended = true;
  killHelper();
  wakeAll();
}

// ---- Real threads ----

uint64_t NativeCpu::threadId() const { return real && tc ? tc->id : 0; }

void NativeCpu::hostWait(bool begin) {
  if (!real || !tlk)
    return;

  if (begin) {
    hostWaits++;

    if (helperGone)
      goneCv.notify_one();

    tlk->unlock();
  } else {
    takeLock(*tlk);
    hostWaits--;
  }
}

// A thread that receives from the helper sees its end. One that waits in a host
// call does not, and the call may never return: another thread of the loader
// then ends the program. While no thread is in a host call, it leaves that to
// the others, because the helper also ends after its last thread, whose message
// may not have been read yet. It starts with the first call that can wait: a
// loader with one thread is faster (locks and malloc).
void NativeCpu::watchProgram() {
  if (!real || !tlk || watched)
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
      goneCv.wait(l, [this] { return ended || hostWaits > 0; });

      if (ended)
        return;

      endProgram(std::make_exception_ptr(helperFailure()));
      tlk = &l; // for shutdown()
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
  endCv.notify_all();
  goneCv.notify_all();
  wakeVforks();

  for (auto &kv : chans)
    kv.second->cv.notify_all();
}

NativeCpu::Chan *NativeCpu::findThread(uint64_t id) {
  auto it = chans.find(id);
  return it == chans.end() ? nullptr : it->second;
}

void NativeCpu::threadEnded(Chan &ch) {
  live--;
  ch.done = true;
  ch.running = false;

  // The runtime gives the number to a new thread as soon as the tid word is
  // clear, which can be earlier.
  if (findThread(ch.id) == &ch) {
    chans.erase(ch.id);
    setRecord(ch.id, -1);
    handler->threadGone(ch.id);
  }

  freeRecords.push_back(ch.record);
  ch.cv.notify_all();
  endCv.notify_all();
}

// The thread asks the loader after a futex wait when it is held or has
// registers of thread_set_state to take.
void NativeCpu::setStop(Chan &ch) {
  __atomic_store_n(&record(ch)->stop,
                   ch.held() || !ch.newState.empty() ? 1u : 0u,
                   __ATOMIC_SEQ_CST);
}

// The thread is held: wait until it runs no code of the program. It has stopped
// when the loader has its message, or when it waits in a futex call of the
// helper, after which it sees Shared::stop. Elsewhere SIGALRM stops it; the
// helper drops a signal that comes while it returns to the program, so the
// signal is repeated. False: the thread has ended.
bool NativeCpu::waitStopped(Chan &ch) {
  Shared *s = record(ch);
  ch.waits++;

  while (!ended && !ch.done && ch.held() && ch.running &&
         !__atomic_load_n(&s->waiting, __ATOMIC_SEQ_CST)) {
    int tid = (int)__atomic_load_n(&s->tid, __ATOMIC_ACQUIRE);

    if (tid && pid > 0 && helperRuns())
      syscall(SYS_tgkill, pid, tid, SIGALRM);

    ch.cv.wait_for(*tlk, std::chrono::milliseconds(1));
  }

  ch.waits--;
  return !ch.done;
}

// Deletes the channels of the threads that have ended and that no other thread
// uses any more.
void NativeCpu::dropEnded() {
  workers.erase(std::remove_if(workers.begin(), workers.end(),
                               [](const std::unique_ptr<Chan> &w) {
                                 return w->served && !w->waits && !w->inspected;
                               }),
                workers.end());
}

// The current thread has stopped (the loader has its message): keep it while it
// is held, then give it the registers of thread_set_state.
void NativeCpu::park(Chan &ch, std::unique_lock<std::mutex> &l) {
  const double deadline = limitOf(ch);

  if (ch.held()) {
    // other threads must see the mappings that its call changed
    sendBlock(ch, false);
  }

  while (ch.held() && !ended) {
    if (!deadline) {
      ch.cv.wait(l);
      continue;
    }

    double left = deadline - nowS();

    if (left <= 0) {
      timedOut = true;
      endProgram(nullptr);
      return;
    }

    ch.cv.wait_for(l, std::chrono::duration<double>(left));
  }

  if (!ch.newState.empty()) {
    changeState(ch.regs, ch.newState);
    ch.newState.clear();
    setStop(ch);
  }
}

int NativeCpu::suspendThread(uint64_t id) {
  Chan *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  ch->suspended++;
  setStop(*ch);

  if (ch == tc)
    return darwin::MACH_SUCCESS; // serve() keeps the answer to this call

  return waitStopped(*ch) ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

int NativeCpu::resumeThread(uint64_t id) {
  Chan *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  if (!ch->suspended)
    return darwin::MACH_FAILURE;

  ch->suspended--;
  setStop(*ch);
  ch->cv.notify_all();
  return darwin::MACH_SUCCESS;
}

int NativeCpu::accessThread(uint64_t id, std::vector<uint64_t> &state,
                            bool write) {
  Chan *ch = findThread(id);

  if (!ch)
    return darwin::MACH_INVALID_ARGUMENT;

  if (ch == tc) {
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
      regs = ch->regs;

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
    ch->cv.notify_all();
  }

  return alive ? darwin::MACH_SUCCESS : darwin::MACH_TERMINATED;
}

void NativeCpu::serve(Chan &ch, std::unique_lock<std::mutex> &l) {
  struct Reset { // L is gone when the function returns
    ~Reset() { tlk = nullptr; }
  } reset;

  tc = &ch;
  tlk = &l;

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
      ch.cv.notify_all();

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
        park(ch, l);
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
  mainChan.started = true; // an end of the channel is the end of the helper

  if (pid == -1)
    launch();

  mainChan.regs[slots->pc] = start & wmask;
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
  setRecord(mainChan.id, mainChan.record);
  *lastSignal() = 1;
  setProgramPid();
  record(mainChan)->mask = handler->signalMask();
  ops.push_back({REAL_THREADS, (uint64_t)guestWord, libStart, libSize, fd, true,
                 nullptr, false});
  sendBlock(mainChan);
  serve(mainChan, l);
  finish(mainChan, l);
  abort(); // the primary thread does not return from finish
}

// The guest thread of the primary thread has ended: wait for the others.
void NativeCpu::awaitEnd(std::unique_lock<std::mutex> &l) {
  while (!ended && live > 0) {
    if (limit) {
      double left = limit - nowS();

      if (left <= 0) {
        timedOut = true;
        endProgram(nullptr);
        return;
      }

      endCv.wait_for(l, std::chrono::duration<double>(left));
    } else {
      endCv.wait(l);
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
void NativeCpu::finish(Chan &ch, std::unique_lock<std::mutex> &l) {
  if (!ended) {
    if (&ch != primary)
      return; // only this thread has ended

    awaitEnd(l);
  }

  tlk = &l; // for shutdown()
  handler->endProcess([this] { return threadsResult(); });
}

// Whether the helper has room for the channel of one more thread. The threads
// also receive descriptors of mappings, most of them one at a time, and the
// helper cannot go on without one of these.
bool NativeCpu::helperHasRoom() const {
  const rlim_t threads = (rlim_t)live + 1, others = 8;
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
  std::unique_ptr<Chan> ch(new Chan);
  ch->sock = sv[0];
  ch->id = id;
  ch->regs.assign(slots->nregs, 0);
  Chan *raw = ch.get();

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
  chans[id] = raw;
  ops.push_back({SPAWN, pc, sp, 0, sv[1], true, nullptr, false});
  ops.push_back(
      {SPAWN_ARGS, a0, a1, (uint64_t)raw->record, -1, false, nullptr, false});
  workers.push_back(std::move(ch));
  live++;
  return 0;
}
} // namespace native

uint64_t hostLowestAddress() {
  static const uint64_t Lowest = [] {
    unsigned long long v = 0;
    FILE *f = fopen("/proc/sys/vm/mmap_min_addr", "r");

    if (f) {
      if (fscanf(f, "%llu", &v) != 1)
        v = 0;

      fclose(f);
    }

    return (uint64_t)v;
  }();
  return Lowest;
}

std::unique_ptr<Cpu> makeNativeCpu(ArchKind arch,
                                   const std::vector<std::string> &argv,
                                   CpuHandler *h, bool real) {
  if (!nativeHostRuns(arch)) {
    const std::string program =
        argv[0] + ": --native runs " + archInfo(arch).name + " programs ";

    if (sizeof(void *) == 4 && archInfo(arch).wide)
      throw Fail(EXIT_BAD_IMAGE, program + "with a 64-bit macho-run only");

    utsname u;
    uname(&u);
    throw Fail(EXIT_BAD_IMAGE, program + "on " +
                                   (archInfo(arch).x86 ? "x86" : "aarch64") +
                                   " hosts only, this one is " + u.machine);
  }

  return std::unique_ptr<Cpu>(new native::NativeCpu(arch, argv, h, real));
}

#else
// other hosts: the native mode needs seccomp, memfd and Linux system calls;
// driver/options.cpp rejects --native.

#include "cpu/cpu.h"
#include "guest/darwin-errors.h"
#include "support/bytes.h"

uint64_t hostLowestAddress() { return 0; }

std::unique_ptr<Cpu> makeNativeCpu(ArchKind, const std::vector<std::string> &,
                                   CpuHandler *, bool) {
  throw Fail(EXIT_BAD_IMAGE, "--native needs a Linux host");
}

#endif
