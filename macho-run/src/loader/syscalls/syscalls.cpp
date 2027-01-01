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

#include "core/call-workers.h"
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/clock.h"
#include "syscalls/system/dyld.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/system/system-info.h"
#include <cerrno>
#include <new>
#include <stdexcept>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

Signals &Syscalls::signals() { return machine.signals(); }

void Syscalls::beforeTransfer(int fd, bool forWrite, size_t n, bool all) {
  if (!cooperative())
    return;

  const int flags = fcntl(fd, F_GETFL);
  struct stat st;
  pollfd p;
  p.fd = fd;
  p.events = forWrite ? POLLOUT : POLLIN;
  p.revents = 0;

  // A descriptor that is ready for writing has room for PIPE_BUF bytes, but the
  // rest of a longer write can wait.
  willNotBlock = (flags >= 0 && (flags & O_NONBLOCK)) ||
                 (!all && n <= PIPE_BUF && poll(&p, 1, 0) != 0) ||
                 (fstat(fd, &st) == 0 && S_ISREG(st.st_mode));
  beforeWait();
}

void Syscalls::waitMaskBegin(uint32_t mask) {
  machine.signals().waitMaskBegin(mask);
}

void Syscalls::waitMaskEnd() { machine.signals().waitMaskEnd(); }

bool Syscalls::cooperative() const {
  return !machine.cpu().realThreads() && machine.scheduler().multi() &&
         !CallWorkers::onWorker();
}

void Syscalls::brokenPipe(int fd) {
  if (!descriptors.hasNoSigpipe(fd))
    machine.signals().sigpipe();
}

// With --trace the same call runs inside dispatchTraced (syscalls/trace.cpp).
void Syscalls::dispatch() {
  machine.mem().checkTails();

  willNotBlock = false;

  try {
    if (machine.traceOut)
      dispatchTraced();
    else
      dispatchCall();
  } catch (const Deferred &) {
    machine.scheduler().deferCall();
    return;
  }

  machine.signals().afterCall();
}

// The calls that take pointers of the program straight to the kernel on Darwin.
static bool failsWithEfault(uint64_t num) {
  switch (num) {
  case guest::Call::OPEN_WITH_ERRNO:
  case guest::Call::UNLINK:
  case guest::Call::FILE_INFO:
  case guest::Call::FILE_OP:
  case guest::Call::RENAME_FLAGS:
  case guest::Call::NET:
  case guest::Call::ENTROPY:
    return true;
  }

  return false;
}

// With --trace: where the program called abort and the chain of frame pointers.
void Syscalls::traceAbort() {
  Memory &m = machine.mem();

  if (machine.traceOut) {
    FILE *out = machine.traceOut;
    fprintf(out, "abort %s\n", machine.where().c_str());
    uint64_t fp = machine.reg(Reg::FP);
    // ARM32: frame pointer r7, two 4 byte words per frame
    bool w32 = !machine.arch().reg64;

    for (int i = 0; i < 32; i++) {
      uint64_t fr[2];

      if (w32) {
        uint32_t f32[2];

        if (!m.read(fp, f32, 8))
          break;

        fr[0] = f32[0];
        fr[1] = f32[1];
      } else if (!m.read(fp, fr, 16)) {
        break;
      }

      fprintf(out, "frame %#llx %#llx\n", (unsigned long long)fp,
              (unsigned long long)fr[1]);
      if (fr[0] <= fp)
        break;

      fp = fr[0];
    }

    fflush(out);
  }
}

// unlink(path). Darwin refuses a directory with EPERM, Linux with EISDIR.
static int64_t unlinkPath(Machine &machine, uint64_t path) {
  if (unlink(machine.mem().path(path).c_str()) == 0)
    return 0;

  return -fileError(errno == EISDIR ? EPERM : errno);
}

// Random bytes of the host, up to 256 at once.
static int64_t entropy(Machine &machine, uint64_t buffer, uint64_t size) {
  uint8_t b[256];

  if (size > sizeof b)
    return -EIO;

#ifdef __linux__
  if (getentropy(b, size) != 0)
    throw Fail(EXIT_INTERNAL, "getentropy failed");
#else
  arc4random_buf(b, size);
#endif
  return machine.mem().store(buffer, b, size) ? 0 : -EFAULT;
}

// FILE_INFO and FILE_OP return the positive error.
void Syscalls::fail(uint64_t num, int error) {
  machine.setRet(num == guest::Call::FILE_INFO || num == guest::Call::FILE_OP
                     ? error
                     : -error);
}

void Syscalls::dispatchCall() {
  const uint64_t num = machine.reg(Reg::NUMBER);

  try {
    serveCall(num);
  } catch (const ProgramAddressFault &) {
    if (!failsWithEfault(num))
      throw;
    fail(num, darwin::BAD_ADDRESS);
    // The sizes that a program passes must not end the loader.
  } catch (const std::bad_alloc &) {
    fail(num, darwin::NO_MEMORY);
  } catch (const std::length_error &) {
    fail(num, darwin::NO_MEMORY);
  }
}

// The system call 'num' of the program. The arguments are in the registers, as
// the stubs of the runtime leave them (src/macho-runtime/syscalls/). Most calls
// return one value or -errno of Darwin: their functions return it and it is set
// at the end. The calls of serveOtherCall() are different.
void Syscalls::serveCall(uint64_t num) {
  const uint64_t arg0 = machine.reg(Reg::ARG0);
  const uint64_t arg1 = machine.reg(Reg::ARG1);
  const uint64_t arg2 = machine.reg(Reg::ARG2);

  // the calls of green threads and of signals
  if (Scheduler::isThreadCall(num)) {
    machine.signals().threadCall(num, arg0);
    machine.scheduler().syscall(num, arg0, arg1);
    return;
  }

  if (Signals::isCall(num)) {
    machine.signals().syscall(num);
    return;
  }

  // Some calls of the child of a vfork have to run in the parent.
  if (machine.cpu().isVforkChild() && parentRuns(num))
    return;

  int64_t result = 0;

  switch (num) {
  case guest::Call::WRITE: // write(fd, buffer, size)
    result = files.write((int)arg0, arg1, arg2, false);
    break;
  case guest::Call::WRITEV: // writev(fd, iov, count)
    result = files.write((int)arg0, arg1, arg2, true);
    break;
  case guest::Call::READ: // read(fd, buffer, size)
    result = files.read((int)arg0, arg1, arg2, false);
    break;
  case guest::Call::READV: // readv(fd, iov, count)
    result = files.read((int)arg0, arg1, arg2, true);
    break;
  case guest::Call::OPEN: // open(path, flags, mode), -1 on failure
    result = files.open(arg0, arg1, arg2, false);
    break;
  case guest::Call::OPEN_WITH_ERRNO: // the same, -errno on failure
    result = files.open(arg0, arg1, arg2, true);
    break;
  case guest::Call::CLOSE: // close(fd)
    result = files.close((int)arg0);
    break;
  case guest::Call::UNLINK: // unlink(path)
    result = unlinkPath(machine, arg0);
    break;
  case guest::Call::GET_PID: // getpid()
    result = getpid();
    break;
  case guest::Call::GET_PPID: // getppid()
    result = getppid();
    break;
  case guest::Call::ENTROPY: // mrun_entropy(buffer, size)
    result = entropy(machine, arg0, arg1);
    break;
  // lseek(fd, offset, whence). On 32 bits the offset takes two registers, and
  // the result has its upper half in a second one.
  case guest::Call::SEEK:
    result = files.seek((int)arg0, arg1, arg2, machine.reg(Reg::ARG3));
    if (!machine.arch().reg64)
      machine.cpu().setResultHigh((uint64_t)result >> 32);
    break;
  // dup2(from, to). The upper half of an arm64 register that carries an int is
  // undefined.
  case guest::Call::DUP2:
    result = files.dup2((int)arg0, (int)arg1);
    break;
  case guest::Call::PIPE: // pipe(int[2])
    result = files.pipe(arg0);
    break;
  case guest::Call::DIRECT:
    result = 0;
    break;
  case guest::Call::KQUEUE:
    result = kqueues.call(arg0, arg1);
    break;
  case guest::Call::THREAD_POINTER: // the native helper does it itself
    result = machine.cpu().setThreadPointer(arg0) ? 0 : -ENOSYS;
    break;
  default:
    serveOtherCall(num, arg0, arg1, arg2);
    return;
  }

  machine.setRet(result);
}

// The calls that have no result or whose function sets the result registers
// itself. FILE_INFO and FILE_OP return 0 or a positive error number of Darwin,
// their values go to memory.
void Syscalls::serveOtherCall(uint64_t num, uint64_t arg0, uint64_t arg1,
                              uint64_t arg2) {
  switch (num) {
  case guest::Call::EXIT: // exit(status)
    machine.exitStatus = (int)(arg0 & 0xff);
    machine.cpu().stop();
    return;
  case guest::Call::ABORT: // abort()
    traceAbort();
    // ends the loader by SIGABRT, as Darwin's abort()
    machine.signals().abortProgram();
    return;
  case guest::Call::FILE_INFO: // stat(), access(), realpath() and others
    machine.setRet(fileCalls.info(arg0, arg1, arg2));
    return;
  case guest::Call::FILE_OP: // calls on files, by the operation in the block
    machine.setRet(fileCalls.operation(arg0));
    return;
  case guest::Call::SPAWN: // posix_spawn()
    machine.setRet(processCalls.spawn(arg0));
    return;
  case guest::Call::CLOCK: { // the clocks of the host
    uint64_t ns = 0;

    // A 32-bit program gets the high word in the second argument register, as
    // lseek does.
    if (hostClock(machine, arg0, ns) && !machine.arch().reg64) {
      machine.cpu().setResultHigh(ns >> 32);
      ns &= 0xffffffffull;
    }

    machine.setRet((int64_t)ns);
    return;
  }
  case guest::Call::HOST_INFO: // the CPUs of the host, --fixed-clock
    machine.setRet(hostInformation(machine, arg0));
    return;
  case guest::Call::TERMINAL_INFO: // the size of a terminal
    machine.setRet(terminals.windowSize(arg0));
    return;
  case guest::Call::NET: // sockets, poll(), name lookups (network/)
    sysNet(arg0, arg1);
    return;
  case guest::Call::SEM_OPEN: // sem_open(name, oflag, mode, value)
    machine.setRet(semaphores.open(arg0, arg1, arg2, machine.reg(Reg::ARG3)));
    return;
  case guest::Call::SEM: // the other calls of named semaphores
    machine.setRet(semaphores.serve(arg0, arg1));
    return;
  case guest::Call::SYS_INFO: // sysctl() and the host queries of Mach
    machine.setRet(
        systemInfo(machine, arg0, arg1, arg2, machine.reg(Reg::ARG3)));
    return;
  // mrun_thread_ctl(op, thread, buffer, size): see Scheduler::control
  case guest::Call::THREAD_CONTROL:
    machine.scheduler().control(arg0, arg1, arg2, machine.reg(Reg::ARG3));
    return;
  case guest::Call::EXTRAS: // extended attributes, pseudo terminals
    machine.setRet(sysExtras(arg0, arg1));
    return;
  case guest::Call::DYLD: // dlopen() and friends
    machine.setRet(dyldCall(machine, arg0));
    return;
  case guest::Call::RENAME_FLAGS: // renameatx_np()
    machine.setRet(fileCalls.renameFlags(arg0));
    return;
  case guest::Call::MACH_SESSION: // the directory for Mach IPC
    machine.setRet(machSessionPath(machine, arg0, arg1));
    return;
  case guest::Call::SYSV_IPC: // System V semaphores, memory and queues
    machine.setRet(systemV.serve(arg0, arg1));
    return;
  case guest::Call::WAIT: // wait4(pid, status, options, usage)
    machine.setRet(processCalls.waitFor(arg0, arg1, arg2));
    return;
  case guest::Call::PROCESS: // ids and resource limits
    machine.setRet(processCalls.processInfo(arg0, arg1, arg2));
    return;
  case guest::Call::FORK: // fork()
    machine.setRet(processCalls.forkProgram(false));
    return;
  case guest::Call::VFORK: // vfork()
    machine.setRet(processCalls.vforkProgram());
    return;
  case guest::Call::LEGACY_SPAWN: // posix_spawn() of older runtimes
    machine.setRet(processCalls.spawnLegacy(arg0, arg1, arg2));
    return;
  case guest::Call::EXECV:
  // execv(path, argv) with the environment of the loader's options, and
  // execve(path, argv, envp)
  case guest::Call::EXECVE:
    machine.setRet(processCalls.exec(num == guest::Call::EXECVE, arg0, arg1,
                                     arg2, machine.reg(Reg::ARG3)));
    return;
  default: // mmap() and the other calls on memory (memory/memory-calls.cpp)
    machine.setRet(memory.serve(num, arg0, arg1, arg2));
    return;
  }
}
