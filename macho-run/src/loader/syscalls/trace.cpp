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

// The system call log of --trace: one line per call, like strace.
//   [thread] Name(arguments) = result
// The line of a call that does not return (Exit, Abort, Execv, Execve,
// FutexWait, FutexWaitSig, ThreadYield, ThreadExit, an unknown number) is
// written before the call runs.
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/call-numbers.h"
#include "guest/darwin-errors.h"
#include "syscalls/syscalls.h"
#include "syscalls/trace.h"
#include <cstdio>

namespace {

// How a call reports an error. Check the call in the dispatcher before adding a
// row.
enum class Result {
  PLAIN,             // the value is the result
  MINUS1,            // -1 on error, no errno
  NEG_ERRNO,         // -errno on error
  POS_ERRNO,         // 0 or a Darwin errno
  KERN,              // 0 or a Mach kern_return_t
  ADDRESS,           // an address, or -1
  ADDRESS_NEG_ERRNO, // an address, or -errno
};

struct CallInfo {
  uint64_t num;
  const char *name;
  Result result;
  bool returns; // false: the line is written before the call
};

const CallInfo Calls[] = {
    {guest::Call::EXIT, "Exit", Result::PLAIN, false},
    {guest::Call::READ, "Read", Result::NEG_ERRNO, true},
    {guest::Call::WRITE, "Write", Result::NEG_ERRNO, true},
    {guest::Call::READV, "Readv", Result::NEG_ERRNO, true},
    {guest::Call::WRITEV, "Writev", Result::NEG_ERRNO, true},
    {guest::Call::OPEN, "Open", Result::MINUS1, true},
    {guest::Call::CLOSE, "Close", Result::NEG_ERRNO, true},
    {guest::Call::UNLINK, "Unlink", Result::NEG_ERRNO, true},
    {guest::Call::GET_PID, "GetPid", Result::PLAIN, true},
    {guest::Call::GET_PPID, "GetPpid", Result::PLAIN, true},
    {guest::Call::MMAP, "Mmap", Result::ADDRESS, true},
    {guest::Call::MUNMAP, "Munmap", Result::NEG_ERRNO, true},
    {guest::Call::MADVISE, "Madvise", Result::NEG_ERRNO, true},
    {guest::Call::MPROTECT, "Mprotect", Result::NEG_ERRNO, true},
    {guest::Call::MSYNC, "Msync", Result::NEG_ERRNO, true},
    {guest::Call::MINCORE, "Mincore", Result::NEG_ERRNO, true},
    {guest::Call::MLOCK, "Mlock", Result::NEG_ERRNO, true},
    {guest::Call::MUNLOCK, "Munlock", Result::NEG_ERRNO, true},
    {guest::Call::MINHERIT, "Minherit", Result::NEG_ERRNO, true},
    {guest::Call::MMAP_BLOCK, "MmapBlock", Result::ADDRESS_NEG_ERRNO, true},
    {guest::Call::CACHE_FLUSH, "CacheFlush", Result::PLAIN, true},
    {guest::Call::DISCARD, "Discard", Result::NEG_ERRNO, true},
    {guest::Call::SEM_OPEN, "SemOpen", Result::NEG_ERRNO, true},
    {guest::Call::SEM, "Sem", Result::NEG_ERRNO, true},
    {guest::Call::MMAP_LOW, "MmapLow", Result::ADDRESS, true},
    {guest::Call::SEEK, "Seek", Result::MINUS1, true},
    {guest::Call::ABORT, "Abort", Result::PLAIN, false},
    {guest::Call::VM_ALLOCATE, "VmAllocate", Result::KERN, true},
    {guest::Call::VM_DEALLOCATE, "VmDeallocate", Result::KERN, true},
    {guest::Call::VM_REMAP, "VmRemap", Result::KERN, true},
    {guest::Call::FILE_INFO, "FileInfo", Result::POS_ERRNO, true},
    {guest::Call::FILE_OP, "FileOp", Result::POS_ERRNO, true},
    {guest::Call::OPEN_WITH_ERRNO, "OpenWithErrno", Result::NEG_ERRNO, true},
    {guest::Call::SPAWN, "Spawn", Result::POS_ERRNO, true},
    {guest::Call::WAIT, "Wait", Result::NEG_ERRNO, true},
    {guest::Call::FORK, "Fork", Result::NEG_ERRNO, true},
    {guest::Call::VFORK, "Vfork", Result::NEG_ERRNO, true},
    {guest::Call::EXECVE, "Execve", Result::NEG_ERRNO, false},
    {guest::Call::LEGACY_SPAWN, "LegacySpawn", Result::POS_ERRNO, true},
    {guest::Call::EXECV, "Execv", Result::NEG_ERRNO, false},
    {guest::Call::DUP2, "Dup2", Result::NEG_ERRNO, true},
    {guest::Call::ENTROPY, "Entropy", Result::NEG_ERRNO, true},
    {guest::Call::PIPE, "Pipe", Result::NEG_ERRNO, true},
    {guest::Call::THREAD_CREATE, "ThreadCreate", Result::NEG_ERRNO, true},
    {guest::Call::THREAD_WAIT, "FutexWait", Result::PLAIN, false},
    {guest::Call::THREAD_WAIT_SIGNAL, "FutexWaitSig", Result::PLAIN, false},
    {guest::Call::THREAD_WAKE, "FutexWake", Result::PLAIN, true},
    {guest::Call::THREAD_YIELD, "ThreadYield", Result::PLAIN, false},
    {guest::Call::THREAD_EXIT, "ThreadExit", Result::PLAIN, false},
    {guest::Call::CLOCK, "Clock", Result::PLAIN, true},
    {guest::Call::HOST_INFO, "HostInfo", Result::PLAIN, true},
    {guest::Call::DIRECT, "Direct", Result::PLAIN, true},
    {guest::Call::TERMINAL_INFO, "TerminalInfo", Result::PLAIN, true},
    {guest::Call::PROCESS, "Process", Result::NEG_ERRNO, true},
    {guest::Call::NET, "Net", Result::NEG_ERRNO, true},
    {guest::Call::KQUEUE, "Kqueue", Result::NEG_ERRNO, true},
    {guest::Call::KILL, "Kill", Result::NEG_ERRNO, true},
    {guest::Call::SIG_ACTION, "SigAction", Result::NEG_ERRNO, true},
    {guest::Call::SIG_PROC_MASK, "SigProcMask", Result::NEG_ERRNO, true},
    {guest::Call::SIG_PENDING, "SigPending", Result::NEG_ERRNO, true},
    {guest::Call::SIG_ALT_STACK, "SigAltStack", Result::NEG_ERRNO, true},
    {guest::Call::SET_ITIMER, "SetITimer", Result::NEG_ERRNO, true},
    {guest::Call::GET_ITIMER, "GetITimer", Result::NEG_ERRNO, true},
    {guest::Call::SIG_SUSPEND, "SigSuspend", Result::NEG_ERRNO, true},
    {guest::Call::SIG_WAIT, "SigWait", Result::NEG_ERRNO, true},
    {guest::Call::SIG_RETURN, "SigReturn", Result::PLAIN, false},
    {guest::Call::PTHREAD_KILL, "PthreadKill", Result::NEG_ERRNO, true},
    {guest::Call::PTHREAD_SIG_MASK, "PthreadSigMask", Result::NEG_ERRNO, true},
    {guest::Call::DYLD, "Dyld", Result::PLAIN, true},
    {guest::Call::SYS_INFO, "SysInfo", Result::PLAIN, true},
    {guest::Call::EXTRAS, "Extras", Result::NEG_ERRNO, true},
    {guest::Call::SYSV_IPC, "SysvIpc", Result::NEG_ERRNO, true},
    {guest::Call::THREAD_POINTER, "ThreadPointer", Result::PLAIN, true},
    {guest::Call::THREAD_CONTROL, "ThreadControl", Result::PLAIN, true},
    {guest::Call::VM_QUERY, "VmQuery", Result::PLAIN, true},
    {guest::Call::RENAME_FLAGS, "RenameFlags", Result::NEG_ERRNO, true},
};

const CallInfo *findCall(uint64_t num) {
  for (const CallInfo &c : Calls)
    if (c.num == num)
      return &c;

  return nullptr;
}

// Darwin errno values (the program sees these, not the Linux ones).
const char *errnoName(int64_t e) {
  static const char *const Names[] = {
      nullptr,      "EPERM",  "ENOENT",  "ESRCH",   "EINTR",  "EIO",
      "ENXIO",      "E2BIG",  "ENOEXEC", "EBADF",   "ECHILD", "EDEADLK",
      "ENOMEM",     "EACCES", "EFAULT",  "ENOTBLK", "EBUSY",  "EEXIST",
      "EXDEV",      "ENODEV", "ENOTDIR", "EISDIR",  "EINVAL", "ENFILE",
      "EMFILE",     "ENOTTY", "ETXTBSY", "EFBIG",   "ENOSPC", "ESPIPE",
      "EROFS",      "EMLINK", "EPIPE",   "EDOM",    "ERANGE", "EAGAIN",
      "EINPROGRESS"};

  if (e > 0 && e < (int64_t)(sizeof Names / sizeof Names[0]))
    return Names[e];

  switch (e) {
  case darwin::NOT_SUPPORTED:
    return "ENOTSUP";
  case darwin::TOO_MANY_SYMBOLIC_LINKS:
    return "ELOOP";
  case darwin::NAME_TOO_LONG:
    return "ENAMETOOLONG";
  case darwin::NOT_EMPTY:
    return "ENOTEMPTY";
  case darwin::VALUE_TOO_LARGE:
    return "EOVERFLOW";
  }

  return nullptr;
}

std::string errnoText(int64_t e) {
  const char *n = errnoName(e);
  return n ? fmt("%s (%lld)", n, (long long)e)
           : fmt("errno %lld", (long long)e);
}

using trace::dec;
using trace::hex;

// The result of the call 'num' as the program got it.
int64_t result(Machine &machine, uint64_t num) {
  const ArchInfo &ai = machine.arch();
  int64_t v = (int64_t)machine.reg(Reg::RESULT);

  if (ai.ws == 4 && num != guest::Call::SEEK)
    v = (int32_t)v;

  if (num == guest::Call::SEEK && !ai.reg64)
    v = (int64_t)((uint32_t)v | (machine.reg(Reg::ARG1) << 32));

  return v;
}

std::string resultText(Result kind, int64_t v) {
  switch (kind) {
  case Result::MINUS1:
    return dec(v);

  case Result::ADDRESS:
    return v == -1 ? dec(v) : hex((uint64_t)v);

  case Result::ADDRESS_NEG_ERRNO:
    return v < 0 && v > -4096 ? "-1 " + errnoText(-v) : hex((uint64_t)v);

  case Result::NEG_ERRNO:
    return v < 0 ? "-1 " + errnoText(-v) : dec(v);

  case Result::POS_ERRNO:
    return v == 0 ? "0" : dec(-1) + " " + errnoText(v);

  case Result::KERN:
    return v == 0                               ? "0"
           : v == darwin::MACH_NO_SPACE         ? "KERN_NO_SPACE (3)"
           : v == darwin::MACH_INVALID_ARGUMENT ? "KERN_INVALID_ARGUMENT (4)"
                                                : dec(v);

  default:
    return dec(v);
  }
}

// Results that carry a value in memory, which 'r0' of the call points to.
std::string valueInMemory(Machine &machine, uint64_t num, uint64_t r0) {
  Memory &m = machine.mem();

  if (num == guest::Call::VM_ALLOCATE) {
    uint64_t addr = 0;

    if (m.read(r0, &addr, machine.arch().ws))
      return " (" + hex(addr) + ")";
  } else if (num == guest::Call::FILE_OP) {
    // pread and pwrite: the byte count
    int64_t b[6], n;

    if (m.read(r0, b, 48) &&
        (b[0] == 0 || b[0] == 1 || b[0] == 18 || b[0] == 19) &&
        m.read(r0 + 40, &n, 8)) {
      return " (" + dec(n) + " bytes)";
    }
  }

  return "";
}

} // namespace

void Syscalls::dispatchTraced() {
  const uint64_t num = machine.reg(Reg::NUMBER);
  const uint64_t r0 = machine.reg(Reg::ARG0);
  const uint64_t r1 = machine.reg(Reg::ARG1);
  const uint64_t r2 = machine.reg(Reg::ARG2);
  FILE *out = machine.traceOut;
  const uint64_t tid = machine.scheduler().currentId();
  const CallInfo *info = findCall(num);

  if (!info) { // an unknown number: the dispatcher will refuse it
    const uint64_t wmask = machine.arch().ws == 4 ? 0xffffffffull : ~0ull;
    fprintf(out, "[%llu] %s(%s, %s, %s)\n", (unsigned long long)tid,
            hex(num).c_str(), hex(r0 & wmask).c_str(), hex(r1 & wmask).c_str(),
            hex(r2 & wmask).c_str());
    fflush(out);
    dispatchCall();
    return;
  }

  const std::string line = fmt("[%llu] ", (unsigned long long)tid) +
                           info->name + "(" +
                           traceArguments(machine, num, r0, r1, r2) + ")";

  if (!info->returns) {
    fprintf(out, "%s\n", line.c_str());
    fflush(out);
  }

  dispatchCall();

  // An exec that comes back has failed.
  if (info->returns || num == guest::Call::EXECV ||
      num == guest::Call::EXECVE) {
    const int64_t v = result(machine, num);
    std::string text = resultText(info->result, v);

    if (v == 0)
      text += valueInMemory(machine, num, r0);

    fprintf(out, "%s = %s\n", line.c_str(), text.c_str());
    fflush(out);
  }
}
