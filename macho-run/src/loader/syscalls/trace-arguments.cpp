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

// The arguments of a call in the log of --trace.
#include "core/machine.h"
#include "guest/call-numbers.h"
#include "guest/darwin-flags.h"
#include "syscalls/trace.h"
#include <cstdio>

using trace::dec;
using trace::hex;

namespace {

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

// Prints the arguments of one call, by the values that the registers had before
// the call ran.
class Arguments {
public:
  Arguments(Machine &machine, uint64_t r0, uint64_t r1, uint64_t r2)
      : machine(machine), m(machine.mem()), ai(machine.arch()), r0(r0), r1(r1),
        r2(r2) {}

  std::string print(uint64_t num) const;

private:
  Machine &machine;
  Memory &m;
  const ArchInfo &ai;
  const uint64_t r0, r1, r2;

  // a signed value of the size of a word
  std::string sint(uint64_t v) const {
    return dec(ai.ws == 4 ? (int64_t)(int32_t)v : (int64_t)v);
  }

  std::string ptr(uint64_t v) const { return hex(v & wordMask()); }
  std::string size(uint64_t v) const { return dec((int64_t)(v & wordMask())); }
  std::string fd(uint64_t v) const { return dec((int32_t)v); }
  std::string path(uint64_t v) const { return quoted(m, v); }
  uint64_t wordMask() const { return ai.ws == 4 ? 0xffffffffull : ~0ull; }

  std::string mmapBlock() const;
  std::string seek() const;
  std::string fileInfo() const;
  std::string fileOp() const;
  std::string spawn() const;
  // Each sets 'args' and returns true for a call of its group.
  bool memoryCall(uint64_t num, std::string &args) const;
  bool threadOrSignalCall(uint64_t num, std::string &args) const;
  std::string otherCall(uint64_t num) const;
};

std::string Arguments::print(uint64_t num) const {
  switch (num) {
  case guest::Call::MMAP_BLOCK:
    return mmapBlock();

  case guest::Call::SEEK:
    return seek();

  case guest::Call::FILE_INFO:
    return fileInfo();

  case guest::Call::FILE_OP:
    return fileOp();

  case guest::Call::SPAWN:
    return spawn();
  }

  std::string args;

  if (memoryCall(num, args) || threadOrSignalCall(num, args))
    return args;

  return otherCall(num);
}

// addr, len, prot, flags, fd, offset
std::string Arguments::mmapBlock() const {
  int64_t b[6];

  if (m.read(r0, b, sizeof b)) {
    return ptr(b[0]) + ", " + size(b[1]) + ", " + std::to_string(b[2]) +
           fmt(", 0x%llx, ", (unsigned long long)b[3]) + std::to_string(b[4]) +
           ", " + std::to_string(b[5]);
  }

  return ptr(r0);
}

std::string Arguments::seek() const {
  uint64_t off = ai.reg64 ? r1 : (r2 | (machine.reg(Reg::ARG3) << 32));
  uint64_t whence = ai.reg64 ? r2 : r1;
  return fd(r0) + ", " + dec((int64_t)off) + ", " + dec((int64_t)whence);
}

std::string Arguments::fileInfo() const {
  std::string args = selector(InfoNames, r2);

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
    return "StatAt, " + ptr(r0) + ", " + ptr(r1);

  default: // GET_CWD, EXECUTABLE_PATH, GMTIME
    args += ", " + ptr(r0) + ", " + ptr(r1);
    break;
  }

  return args;
}

std::string Arguments::fileOp() const {
  int64_t b[6];

  if (!m.read(r0, b, 48))
    return ptr(r0);

  if (b[0] >= 32) {
    return selector(AtNames, (uint64_t)b[0] - 32) + ", " + dec(b[1]) + ", " +
           hex(b[2]) + ", " + hex(b[3]) + ", " + hex(b[4]) + ", " + hex(b[5]);
  }

  std::string args = selector(OpNames, (uint64_t)b[0]);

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

  return args;
}

// block: path, argv, envp, actions, pid pointer
std::string Arguments::spawn() const {
  uint64_t q[5];
  return m.read(r0, q, 40) ? path(q[0]) + ", " + ptr(q[1]) : ptr(r0);
}

bool Arguments::memoryCall(uint64_t num, std::string &args) const {
  switch (num) {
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

  case guest::Call::MUNMAP:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::VM_ALLOCATE:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::VM_DEALLOCATE:
    args = ptr(r0) + ", " + size(r1);
    break;

  case guest::Call::VM_REMAP:
    args = ptr(r0);
    break;

  case guest::Call::VM_QUERY: // what, address, block
    args = dec(r0) + ", " + ptr(r1) + ", " + ptr(r2);
    break;

  default:
    return false;
  }

  return true;
}

bool Arguments::threadOrSignalCall(uint64_t num, std::string &args) const {
  switch (num) {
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

  default:
    return false;
  }

  return true;
}

// The calls on files and processes and the rest.
std::string Arguments::otherCall(uint64_t num) const {
  switch (num) {
  case guest::Call::EXIT:
    return fd(r0);

  case guest::Call::READ:
  case guest::Call::WRITE:
  case guest::Call::READV:
  case guest::Call::WRITEV:
    return fd(r0) + ", " + ptr(r1) + ", " + size(r2);

  case guest::Call::OPEN:
  case guest::Call::OPEN_WITH_ERRNO:
    return path(r0) + ", " + openFlags(r1) + ", " +
           fmt("%#o", (unsigned)(r2 & 0777));

  case guest::Call::CLOSE:
    return fd(r0);

  case guest::Call::UNLINK:
    return path(r0);

  case guest::Call::LEGACY_SPAWN: // (pid*, path, actions)
    return ptr(r0) + ", " + path(r1) + ", " + ptr(r2);

  case guest::Call::EXECV:
    return path(r0) + ", " + ptr(r1);

  case guest::Call::EXECVE:
    return path(r0) + ", " + ptr(r1) + ", " + ptr(r2);

  case guest::Call::WAIT:
    return fd(r0) + ", " + ptr(r1) + ", " + dec(r2 & 0xffffffffull);

  case guest::Call::DUP2:
    return fd(r0) + ", " + fd(r1);

  case guest::Call::PROCESS: // operation, two arguments
    return dec(r0) + ", " + dec(r1) + ", " + dec(r2);

  case guest::Call::PIPE:
    return ptr(r0);

  // 0 realtime, 1 monotonic, 2 CPU time of the process, 3 of the thread
  case guest::Call::CLOCK:
  case guest::Call::DIRECT:
  case guest::Call::HOST_INFO:     // 0 number of CPUs, 1 fixed clock
  case guest::Call::TERMINAL_INFO: // fd
    return dec(r0);

  case guest::Call::RENAME_FLAGS: // block of arguments (files-rename.cpp)
    return ptr(r0);

  case guest::Call::EXTRAS:   // operation (extras.cpp), block of arguments
  case guest::Call::NET:      // operation (network/), block of arguments
  case guest::Call::KQUEUE:   // operation (events/), block of arguments
  case guest::Call::SYSV_IPC: // operation (system-v.cpp), block of arguments
    return dec(r0) + ", " + ptr(r1);

  case guest::Call::SYS_INFO: // what, buffer, size
    return dec(r0) + ", " + ptr(r1) + ", " + size(r2);

  case guest::Call::ENTROPY:
    return ptr(r0) + ", " + dec(r1);

  case guest::Call::THREAD_CREATE:
  case guest::Call::DYLD: // the request (system/dyld.cpp)
    return ptr(r0);

  default: // ABORT, GET_PID, GET_PPID, FORK, THREAD_YIELD, THREAD_EXIT
    return "";
  }
}

} // namespace

std::string traceArguments(Machine &machine, uint64_t num, uint64_t r0,
                           uint64_t r1, uint64_t r2) {
  return Arguments(machine, r0, r1, r2).print(num);
}
