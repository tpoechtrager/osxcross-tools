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
#include "guest/darwin-flags.h"
#include "syscalls/syscalls.h"
#include <cstdio>
#include <cstring>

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

// Darwin errno values (the guest sees these, not the Linux ones).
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

// A string argument: quoted, escaped, cut after 48 characters.
std::string quoted(Memory &m, uint64_t addr) {
  const size_t limit = 48;
  std::string out = "\"";
  bool cut = false;

  for (size_t i = 0;; i++) {
    uint8_t c;

    if (!m.read(addr + i, &c, 1))
      return i ? out + "\"?" : fmt("0x%llx", (unsigned long long)addr);

    if (!c)
      break;

    if (i == limit) {
      cut = true;
      break;
    }

    if (c == '"' || c == '\\') {
      out += '\\';
      out += (char)c;
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\t') {
      out += "\\t";
    } else if (c < 0x20 || c >= 0x7f) {
      out += fmt("\\x%02x", c);
    } else {
      out += (char)c;
    }
  }

  return out + (cut ? "\"..." : "\"");
}

std::string hex(uint64_t v) { return fmt("0x%llx", (unsigned long long)v); }

std::string dec(int64_t v) { return fmt("%lld", (long long)v); }

// Darwin open flags (the values of guest/darwin-flags.h).
std::string openFlags(uint64_t f) {
  static const char *const AccessModes[] = {"O_RDONLY", "O_WRONLY", "O_RDWR",
                                            "O_ACCMODE?"};
  std::string s = AccessModes[f & 3];
  const struct {
    uint64_t bit;
    const char *name;
  } bits[] = {{darwin::APPEND, "O_APPEND"},
              {darwin::CREATE, "O_CREAT"},
              {darwin::TRUNCATE, "O_TRUNC"},
              {darwin::EXCLUSIVE, "O_EXCL"}};
  uint64_t rest = f & ~3ull;

  for (auto &b : bits) {
    if (rest & b.bit) {
      s += std::string("|") + b.name;
      rest &= ~b.bit;
    }
  }

  return rest ? s + "|" + hex(rest) : s;
}

// The selectors of FILE_INFO and FILE_OP: keep in sync with syscalls/files.cpp.
const char *const InfoNames[] = {
    "Stat",  "Lstat",          "Fstat",          "Access", "Realpath", "GetCwd",
    "Pread", "ExecutablePath", "DescriptorPath", "Math",   "Gmtime"};
const char *const OpNames[] = {
    "Pread",        "Pwrite",   "Ftruncate",  "Rename",  "Chmod",
    "Fchmod",       "Truncate", "Utimensat",  "Rmdir",   "Mkdir",
    "MemAvailable", "Chdir",    "ListDir",    "Symlink", "Readlink",
    "Link",         "ReadDir",  "AdvanceDir", "Preadv",  "Pwritev"};

// The operations from 32 on are those of files/file-at.cpp.
const char *const AtNames[] = {
    "Openat", "Mkdirat",  "Unlinkat", "Renameat",  "Symlinkat", "Readlinkat",
    "Linkat", "Fchmodat", "Fchownat", "Utimensat", "Faccessat", "Fcntl",
    "Flock",  "Fsync",    "Statfs",   "Fchdir",    "Umask"};

template <size_t n>
std::string selector(const char *const (&names)[n], uint64_t v) {
  return v < n ? names[v] : hex(v);
}

} // namespace

void Syscalls::dispatchTraced() {
  Memory &m = machine.mem();
  const ArchInfo &ai = machine.arch();
  const uint64_t num = machine.reg(Reg::NUMBER);
  const uint64_t r0 = machine.reg(Reg::ARG0);
  const uint64_t r1 = machine.reg(Reg::ARG1);
  const uint64_t r2 = machine.reg(Reg::ARG2);
  FILE *out = machine.traceOut;
  const uint64_t tid = machine.scheduler().currentId();
  const CallInfo *info = findCall(num);
  const uint64_t wmask = ai.ws == 4 ? 0xffffffffull : ~0ull;
  auto sint = [&](uint64_t v) {
    return dec(ai.ws == 4 ? (int64_t)(int32_t)v : (int64_t)v);
  };
  auto ptr = [&](uint64_t v) { return hex(v & wmask); };
  auto size = [&](uint64_t v) { return dec((int64_t)(v & wmask)); };
  auto fd = [&](uint64_t v) { return dec((int32_t)v); };
  auto path = [&](uint64_t v) { return quoted(m, v); };
  std::string name, args;

  if (!info) { // an unknown number: the dispatcher will refuse it
    fprintf(out, "[%llu] %s(%s, %s, %s)\n", (unsigned long long)tid,
            hex(num).c_str(), ptr(r0).c_str(), ptr(r1).c_str(),
            ptr(r2).c_str());
    fflush(out);
    dispatchCall();
    return;
  }

  name = info->name;

  switch (num) {
  case guest::Call::EXIT:
    args = fd(r0);
    break;

  case guest::Call::READ:
  case guest::Call::WRITE:
  case guest::Call::READV:
  case guest::Call::WRITEV:
    args = fd(r0) + ", " + ptr(r1) + ", " + size(r2);
    break;

  case guest::Call::OPEN:
  case guest::Call::OPEN_WITH_ERRNO:
    args = path(r0) + ", " + openFlags(r1) + ", " +
           fmt("%#o", (unsigned)(r2 & 0777));
    break;

  case guest::Call::CLOSE:
    args = fd(r0);
    break;

  case guest::Call::UNLINK:
    args = path(r0);
    break;

  case guest::Call::MMAP:
  case guest::Call::MMAP_LOW:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::MADVISE:
  case guest::Call::MPROTECT:
  case guest::Call::MSYNC:
  case guest::Call::MINHERIT:
    args = ptr(r0) + ", " + size(r1) + ", " + std::to_string(r2);
    break;

  case guest::Call::MLOCK:
  case guest::Call::MUNLOCK:
  case guest::Call::CACHE_FLUSH:
  case guest::Call::DISCARD:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::MMAP_BLOCK: { // addr, len, prot, flags, fd, offset
    int64_t b[6];

    if (machine.mem().read(r0, b, sizeof b)) {
      args = ptr(b[0]) + ", " + size(b[1]) + ", " + std::to_string(b[2]) +
             fmt(", 0x%llx, ", (unsigned long long)b[3]) +
             std::to_string(b[4]) + ", " + std::to_string(b[5]);
    } else {
      args = ptr(r0);
    }

    break;
  }

  case guest::Call::MUNMAP:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::SEEK: {
    uint64_t off = ai.reg64 ? r1 : (r2 | (machine.reg(Reg::ARG3) << 32));
    uint64_t whence = ai.reg64 ? r2 : r1;
    args = fd(r0) + ", " + dec((int64_t)off) + ", " + dec((int64_t)whence);
    break;
  }

  case guest::Call::FILE_INFO: {
    args = selector(InfoNames, r2);

    switch (r2) {
    case 0: // STAT, LSTAT
    case 1:
      args += ", " + path(r0) + ", " + ptr(r1);
      break;

    case 2: // Fstat
    case 8: // DESCRIPTOR_PATH
      args += ", " + fd(r0) + ", " + ptr(r1);
      break;

    case 3: // Access
      args += ", " + path(r0) + ", " + dec(r1 & 7);
      break;

    case 4: // Realpath
      args += ", " + path(r0) + ", " + ptr(r1);
      break;

    case 6: { // Pread: block of fd, offset, count
      int64_t a[3];

      if (m.read(r0, a, 24)) {
        args += ", " + dec(a[0]) + ", " + ptr(r1) + ", " + dec(a[2]) + ", " +
                dec(a[1]);
      } else {
        args += ", " + ptr(r0) + ", " + ptr(r1);
      }

      break;
    }

    case 9: // Math
      args += ", " + dec(r0);
      break;

    case 32: // STAT_AT: block of dirfd, path and flags
      args = "StatAt, " + ptr(r0) + ", " + ptr(r1);
      break;

    default: // GET_CWD, EXECUTABLE_PATH, GMTIME
      args += ", " + ptr(r0) + ", " + ptr(r1);
      break;
    }

    break;
  }

  case guest::Call::FILE_OP: {
    int64_t b[6];

    if (!m.read(r0, b, 48)) {
      args = ptr(r0);
      break;
    }

    if (b[0] >= 32) {
      args = selector(AtNames, (uint64_t)b[0] - 32) + ", " + dec(b[1]) + ", " +
             hex(b[2]) + ", " + hex(b[3]) + ", " + hex(b[4]) + ", " + hex(b[5]);
      break;
    }

    args = selector(OpNames, (uint64_t)b[0]);

    switch (b[0]) {
    case 0:  // Pread
    case 1:  // Pwrite
    case 18: // Preadv
    case 19: // Pwritev
      args += ", " + dec(b[1]) + ", " + ptr(b[2]) + ", " + dec(b[3]) + ", " +
              dec(b[4]);
      break;

    case 2: // Ftruncate
      args += ", " + dec(b[1]) + ", " + dec(b[4]);
      break;

    case 3: // Rename
      args += ", " + path(b[2]) + ", " + path(b[3]);
      break;

    case 4: // Chmod
      args += ", " + path(b[2]) + ", " + fmt("%#o", (unsigned)(b[4] & 07777));
      break;

    case 5: // Fchmod
      args += ", " + dec(b[1]) + ", " + fmt("%#o", (unsigned)(b[4] & 07777));
      break;

    case 6: // Truncate
      args += ", " + path(b[2]) + ", " + dec(b[4]);
      break;

    case 7: // Utimensat: times in ns, -1 now, -2 unchanged
      args += ", " + path(b[2]) + ", " + dec(b[3]) + ", " + dec(b[4]);
      break;

    case 8: // Rmdir
      args += ", " + path(b[2]);
      break;

    default:
      break;
    }

    break;
  }

  case guest::Call::SPAWN: { // block: path, argv, envp, actions, pid pointer
    uint64_t q[5];
    args = m.read(r0, q, 40) ? path(q[0]) + ", " + ptr(q[1]) : ptr(r0);
    break;
  }

  case guest::Call::LEGACY_SPAWN: // (pid*, path, actions)
    args = ptr(r0) + ", " + path(r1) + ", " + ptr(r2);
    break;

  case guest::Call::EXECV:
    args = path(r0) + ", " + ptr(r1);
    break;

  case guest::Call::EXECVE:
    args = path(r0) + ", " + ptr(r1) + ", " + ptr(r2);
    break;

  case guest::Call::WAIT:
    args = fd(r0) + ", " + ptr(r1) + ", " + dec(r2 & 0xffffffffull);
    break;

  case guest::Call::DUP2:
    args = fd(r0) + ", " + fd(r1);
    break;

  case guest::Call::PROCESS: // operation, two arguments
    args = dec(r0) + ", " + dec(r1) + ", " + dec(r2);
    break;

  case guest::Call::PIPE:
    args = ptr(r0);
    break;

  case guest::Call::VM_ALLOCATE:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::VM_DEALLOCATE:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::VM_REMAP:
  case guest::Call::THREAD_CREATE:
  case guest::Call::DYLD: // the request (syscalls/dyld.cpp)
    args = ptr(r0);
    break;

  case guest::Call::THREAD_WAIT: // address, expected value, microseconds or -1
  case guest::Call::THREAD_WAIT_SIGNAL:
    args = ptr(r0) + ", " + sint(r1) + ", " + sint(r2);
    break;

  case guest::Call::THREAD_WAKE: // address, number of threads or -1
    args = ptr(r0) + ", " + sint(r1);
    break;

  case guest::Call::KILL: // pid or thread number, signal
  case guest::Call::PTHREAD_KILL:
    args = sint(r0) + ", " + dec(r1);
    break;

  case guest::Call::SIG_ACTION:    // signal, act, oact
  case guest::Call::SIG_PROC_MASK: // how, set, oset
  case guest::Call::PTHREAD_SIG_MASK:
  case guest::Call::SET_ITIMER: // which, new, old
    args = dec(r0) + ", " + ptr(r1) + ", " + ptr(r2);
    break;

  case guest::Call::SIG_SUSPEND: // mask
    args = hex(r0 & 0xffffffff);
    break;

  case guest::Call::SIG_PENDING:
  case guest::Call::SIG_RETURN:
    args = ptr(r0);
    break;

  case guest::Call::SIG_ALT_STACK: // ss, oss
  case guest::Call::GET_ITIMER:    // which, value
    args = ptr(r0) + ", " + ptr(r1);
    break;

  // 0 realtime, 1 monotonic, 2 CPU time of the process, 3 of the thread
  case guest::Call::CLOCK:
  case guest::Call::DIRECT:
  case guest::Call::HOST_INFO:     // 0 number of CPUs, 1 fixed clock
  case guest::Call::TERMINAL_INFO: // fd
    args = dec(r0);
    break;

  case guest::Call::RENAME_FLAGS: // block of arguments (files-rename.cpp)
    args = ptr(r0);
    break;

  case guest::Call::EXTRAS:   // operation (extras.cpp), block of arguments
  case guest::Call::NET:      // operation (net.cpp), block of arguments
  case guest::Call::KQUEUE:   // operation (kqueue.cpp), block of arguments
  case guest::Call::SYSV_IPC: // operation (system-v.cpp), block of arguments
    args = dec(r0) + ", " + ptr(r1);
    break;

  case guest::Call::SYS_INFO: // what, buffer, size
    args = dec(r0) + ", " + ptr(r1) + ", " + size(r2);
    break;

  case guest::Call::VM_QUERY: // what, address, block
    args = dec(r0) + ", " + ptr(r1) + ", " + ptr(r2);
    break;

  case guest::Call::ENTROPY:
    args = ptr(r0) + ", " + dec(r1);
    break;

  default: // ABORT, GET_PID, GET_PPID, FORK, THREAD_YIELD, THREAD_EXIT
    break;
  }

  std::string line =
      fmt("[%llu] ", (unsigned long long)tid) + name + "(" + args + ")";

  if (!info->returns) {
    fprintf(out, "%s\n", line.c_str());
    fflush(out);
  }

  dispatchCall();

  if (info->returns || num == guest::Call::EXECV ||
      num == guest::Call::EXECVE) {
    // An exec that comes back has failed.
    int64_t v = (int64_t)machine.reg(Reg::RESULT);
    std::string res;

    if (ai.ws == 4 && num != guest::Call::SEEK)
      v = (int32_t)v;

    switch (info->result) {
    case Result::MINUS1:
      if (num == guest::Call::SEEK && !ai.reg64)
        v = (int64_t)((uint32_t)v | (machine.reg(Reg::ARG1) << 32));

      res = dec(v);
      break;

    case Result::ADDRESS:
      res = v == -1 ? dec(v) : hex((uint64_t)v);
      break;

    case Result::ADDRESS_NEG_ERRNO:
      res = v < 0 && v > -4096 ? "-1 " + errnoText(-v) : hex((uint64_t)v);
      break;

    case Result::NEG_ERRNO:
      res = v < 0 ? "-1 " + errnoText(-v) : dec(v);
      break;

    case Result::POS_ERRNO:
      res = v == 0 ? "0" : dec(-1) + " " + errnoText(v);
      break;

    case Result::KERN:
      res = v == 0                               ? "0"
            : v == darwin::MACH_NO_SPACE         ? "KERN_NO_SPACE (3)"
            : v == darwin::MACH_INVALID_ARGUMENT ? "KERN_INVALID_ARGUMENT (4)"
                                                 : dec(v);
      break;

    default:
      res = dec(v);
      break;
    }

    // Results that carry a value in memory.
    if (v == 0 && num == guest::Call::VM_ALLOCATE) {
      uint64_t addr = 0;

      if (m.read(r0, &addr, ai.ws))
        res += " (" + hex(addr) + ")";
    } else if (v == 0 && num == guest::Call::FILE_OP) {
      // pread and pwrite: the byte count
      int64_t b[6], n;

      if (m.read(r0, b, 48) &&
          (b[0] == 0 || b[0] == 1 || b[0] == 18 || b[0] == 19) &&
          m.read(r0 + 40, &n, 8)) {
        res += " (" + dec(n) + " bytes)";
      }
    }

    fprintf(out, "%s = %s\n", line.c_str(), res.c_str());
    fflush(out);
  }
}
