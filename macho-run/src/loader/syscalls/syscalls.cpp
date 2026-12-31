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

#include "core/machine.h"
#include "host.h"
#include "iov.h"
#include <sys/socket.h>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

void Syscalls::brokenPipe(int fd) {
  if (!noSigpipe.count(fd))
    machine.sigs.sigpipe();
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
    machine.sched.deferCall();
    return;
  }

  machine.sigs.afterCall();
}

// Whether a read failed because nobody has the terminal of a pty master open.
// Linux reports EIO, Darwin the end of the file.
static bool terminalClosed(int fd) {
#ifdef TIOCGPTN
  int error = errno;
  unsigned number;
  bool closed = error == EIO && ioctl(fd, TIOCGPTN, &number) == 0;
  errno = error;
  return closed;
#else
  (void)fd;
  return false;
#endif
}

// A read or write of a regular file does not wait, so no signal ends it.
static bool regularFile(int fd) {
  struct stat st;
  return fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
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

void Syscalls::dispatchCall() {
  const uint64_t num = machine.reg(Reg::NUMBER);

  try {
    serveCall(num);
  } catch (const ProgramAddressFault &) {
    if (!failsWithEfault(num))
      throw;
    // FILE_INFO and FILE_OP return the positive error.
    machine.setRet(num == guest::Call::FILE_INFO || num == guest::Call::FILE_OP
                       ? EFAULT
                       : -EFAULT);
  }
}

void Syscalls::serveCall(uint64_t num) {
  Memory &m = machine.mem();
  const uint64_t r0 = machine.reg(Reg::ARG0);
  const uint64_t r1 = machine.reg(Reg::ARG1);
  const uint64_t r2 = machine.reg(Reg::ARG2);

  if (Scheduler::isThreadCall(num)) {
    machine.sigs.threadCall(num, r0);
    machine.sched.syscall(num, r0, r1);
    return;
  }

  if (Signals::isCall(num)) {
    machine.sigs.syscall(num);
    return;
  }

  if (machine.cpu().isVforkChild() && parentRuns(num))
    return;

  switch (num) {
  case guest::Call::EXIT: // exit(status)
    machine.exitStatus = (int)(r0 & 0xff);
    machine.cpu().stop();
    return;

  case guest::Call::ABORT: { // abort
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

    // ends the loader by SIGABRT, as Darwin's abort()
    machine.sigs.abortProgram();
    return;
  }

  // write(fd, buf, len): the standard descriptors and the files the program
  // opened
  case guest::Call::WRITE:
  case guest::Call::WRITEV: { // writev(fd, iov, count)
    const bool vectored = num == guest::Call::WRITEV;

    if ((int)r0 > 2 && !files.count((int)r0)) {
      machine.setRet(-darwin::BAD_DESCRIPTOR);
      return;
    }

    // as Darwin; size_t of a 32-bit macho-run would also cut it off
    if (!vectored && r2 > INT_MAX) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    bool socket = sockets.count((int)r0) != 0;

    HostIov iov;

    if (vectored ? !r2 || !iov.load(machine, r1, r2, false)
                 : !iov.add(m, r1, r2, false)) {
      machine.setRet(iov.fault ? -fileError(EFAULT)
                               : -darwin::INVALID_ARGUMENT);
      return;
    }

    beforeTransfer((int)r0, true, iov.total());
    ssize_t n;

    // Without a byte to write, writev does not reach the file, so an empty
    // datagram would be lost.
    const bool noWait = socket && sendsNoWait((int)r0);
    auto writeIt = [&](size_t done) -> ssize_t {
      if (noWait) {
        msghdr h = {};
        h.msg_iov = iov.data();
        h.msg_iovlen = iov.count();
        return sendmsg((int)r0, &h, MSG_DONTWAIT);
      }

      if (done) {
        std::vector<iovec> rest = iov.rest(done);
        return writev((int)r0, rest.data(), (int)rest.size());
      }

      return iov.count() ? writev((int)r0, iov.data(), iov.count())
                         : write((int)r0, "", 0);
    };

    Signals::FdWait closable(machine.sigs, (int)r0);

    // A write to a full pipe blocks.
    if (regularFile((int)r0)) {
      machine.promptCall(n, [&] { return writeIt(0); });
    } else if (int64_t g = machine.blockingTransfer(n, iov.total(), writeIt)) {
      machine.setRet(g);
      return;
    }

    if (n < 0 && noWait && errno == EAGAIN)
      errno = ENOBUFS;

    if (n > 0)
      kqueues.wrote((int)r0);

    if (n < 0 && socket && sendReset((int)r0))
      errno = EPIPE;

    if (n < 0 && closable.closedPipe())
      errno = EPIPE;

    if (n < 0 && errno == EPIPE) {
      if (socket && neverConnected((int)r0)) {
        machine.setRet(-darwin::NOT_CONNECTED);
        return;
      }

      brokenPipe((int)r0);
      errno = EPIPE; // neverConnected() asks the socket for its peer
    }

    // sockets: EOPNOTSUPP is 102
    machine.setRet(n < 0 ? -(socket ? socketError(errno) : fileError(errno))
                         : n);
    return;
  }

  // read(fd, buf, len): the standard descriptors and the opened files
  case guest::Call::READ:
  case guest::Call::READV: { // readv(fd, iov, count)
    const bool vectored = num == guest::Call::READV;

    if ((int)r0 > 2 && !files.count((int)r0)) {
      machine.setRet(-darwin::BAD_DESCRIPTOR);
      return;
    }

    // as Darwin; size_t of a 32-bit macho-run would also cut it off
    if (!vectored && r2 > INT_MAX) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    bool socket = sockets.count((int)r0) != 0;

    beforeTransfer((int)r0, false, 0);

    HostIov iov;

    if (vectored ? !r2 || !iov.load(machine, r1, r2, true)
                 : !iov.add(m, r1, r2, true)) {
      machine.setRet(iov.fault ? -fileError(EFAULT)
                               : -darwin::INVALID_ARGUMENT);
      return;
    }

    ssize_t n = 0;

    auto readIt = [&] { return readv((int)r0, iov.data(), iov.count()); };
    Signals::FdWait closable(machine.sigs, (int)r0);

    if (iov.count() && regularFile((int)r0)) {
      machine.promptCall(n, readIt);
    } else if (iov.count()) {
      if (int64_t g = machine.blockingCall(true, n, readIt)) {
        machine.setRet(g);
        return;
      }
    }

    if (n < 0 && (closable.closed() ? closable.closedPipe()
                  : socket          ? unixStreamReset((int)r0)
                                    : terminalClosed((int)r0))) {
      n = 0;
    }

    if (n < 0) {
      machine.setRet(-(socket ? socketError(errno) : fileError(errno)));
      return;
    }

    machine.setRet(iov.filled(n) ? n : -fileError(EFAULT));
    return;
  }

  case guest::Call::OPEN:
  // open(path, flags, mode): Darwin flag values, host file system
  case guest::Call::OPEN_WITH_ERRNO: {
    std::string path = m.path(r0);
    int fd = openHost(AT_FDCWD, path.c_str(), r1, r2);

    if (fd < 0) {
      machine.setRet(num == guest::Call::OPEN_WITH_ERRNO ? -fileError(-fd)
                                                         : -1);
      return;
    }

    machine.setRet(fd);
    return;
  }

  case guest::Call::CLOSE: // close(fd)
    // The standard descriptors are not in `files`, but the guest may close them
    // (minigzip does).
    if (files.count((int)r0) ||
        ((int)r0 <= 2 && fcntl((int)r0, F_GETFD) >= 0)) {
      machine.sigs.closing((int)r0);
      kqueues.closed((int)r0);
      listings.erase((int)r0);
      files.erase((int)r0);
      cloexec.erase((int)r0);
      sockets.erase((int)r0);
      noSigpipe.erase((int)r0);
      shutSides.erase((int)r0);

      // The descriptor is gone whatever close reports, but an error such as EIO
      // reaches the guest.
      machine.setRet(close((int)r0) == 0 ? 0 : -fileError(errno));
    } else {
      machine.setRet(-darwin::BAD_DESCRIPTOR);
    }

    return;
  case guest::Call::UNLINK: // unlink(path)
    if (unlink(m.path(r0).c_str()) == 0) {
      machine.setRet(0);
    } else {
      // Darwin: EPERM for a directory
      machine.setRet(-fileError(errno == EISDIR ? EPERM : errno));
    }

    return;

  case guest::Call::GET_PID:
    machine.setRet(getpid());
    return;

  case guest::Call::GET_PPID:
    machine.setRet(getppid());
    return;

  case guest::Call::ENTROPY: {
    uint8_t b[256];

    if (r1 > sizeof b) {
      machine.setRet(-EIO);
      return;
    }

#ifdef __linux__
    if (getentropy(b, r1) != 0)
      throw Fail(EXIT_INTERNAL, "getentropy failed");
#else
    arc4random_buf(b, r1);
#endif
    machine.setRet(m.store(r0, b, r1) ? 0 : -EFAULT);
    return;
  }

  case guest::Call::SEEK: { // lseek(fd, offset, whence)
    if ((int)r0 > 2 && !files.count((int)r0)) {
      machine.setRet(-darwin::BAD_DESCRIPTOR);

      if (!machine.arch().reg64)
        machine.cpu().setReg(Reg::ARG1, 0xffffffff);

      return;
    }

    int64_t off;
    uint64_t whence;

    if (machine.arch().reg64) {
      off = (int64_t)r1;
      whence = r2;
    } else {
      off = (int64_t)(r2 | (machine.reg(Reg::ARG3) << 32));
      whence = r1;
    } // the runtime normalizes off_t to r2:r3 and whence to r1

// not on OpenBSD, where lseek then fails with EINVAL
#ifdef SEEK_HOLE
    // Darwin's SEEK_HOLE and SEEK_DATA, the other way round on Linux
    if (whence == 3 || whence == 4)
      whence = whence == 3 ? SEEK_HOLE : SEEK_DATA;
#endif

    off_t pos = lseek((int)r0, off, (int)whence);

    if (pos < 0)
      pos = -fileError(errno);

    machine.setRet(pos);

    if (!machine.arch().reg64)
      machine.cpu().setReg(Reg::ARG1, ((uint64_t)pos >> 32) & 0xffffffff);

    return;
  }

  case guest::Call::FILE_INFO:
    sysStat(r0, r1, r2);
    return;

  case guest::Call::FILE_OP:
    sysFileops(r0);
    return;

  case guest::Call::DUP2: { // dup2, including redirection before exec
    // int arguments: the upper half of an arm64 register that carries one is
    // undefined.
    const int from = (int)r0, to = (int)r1;

    if ((from > 2 && !files.count(from)) || to < 0) {
      machine.setRet(-EBADF);
      return;
    }

    if (from != to) {
      machine.sigs.closing(to);
      kqueues.replacing(to);
    }

    int r = dup2(from, to);

    // Linux: another thread opens a file and has the number TO already. That is
    // over soon, unless it is a FIFO.
    for (int i = 0; r < 0 && errno == EBUSY && i < 100; i++) {
      usleep(50);
      r = dup2(from, to);
    }

    if (r < 0) {
      machine.setRet(-processError(errno));

      if (from != to)
        kqueues.replacing(to, true);

      return;
    }

    if (from != to) {
      kqueues.closed(to);
      listings.erase(to);
    }

    if (to > 2) {
      files.insert(to);
      // the guest's flag is applied at exec and spawn
      fcntl(to, F_SETFD, FD_CLOEXEC);
    }

    if (from != to) {
      cloexec.erase(to);
      noSigpipe.erase(to);
      shutSides.erase(to);
    }

    if (sockets.count(from))
      sockets.insert(to);
    else
      sockets.erase(to);

    machine.setRet(to);
    return;
  }

  // pipe(int[2]): both ends are host descriptors, closed on exec as for open
  case guest::Call::PIPE: {
    int fds[2];
#ifdef __APPLE__ // no pipe2
    int rc = pipe(fds);

    if (rc == 0) {
      fcntl(fds[0], F_SETFD, FD_CLOEXEC);
      fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    }
#else
    int rc = pipe2(fds, O_CLOEXEC);
#endif

    if (rc < 0) {
      machine.setRet(-processError(errno));
      return;
    }

    int32_t out[2] = {fds[0], fds[1]};

    if (!m.store(r0, out, 8)) {
      close(fds[0]);
      close(fds[1]);
      machine.setRet(-EFAULT);
      return;
    }

    files.insert(fds[0]);
    files.insert(fds[1]);
    cloexec.erase(fds[0]);
    cloexec.erase(fds[1]);
    machine.setRet(0);
    return;
  }

  case guest::Call::SPAWN:
    sysSpawn(r0);
    return;

  case guest::Call::CLOCK:
    sysClock(r0);
    return;

  case guest::Call::DIRECT:
    machine.setRet(0);
    return;

  case guest::Call::HOST_INFO:
    sysHostInfo(r0);
    return;

  case guest::Call::TERMINAL_INFO:
    sysTerminalInfo(r0);
    return;

  case guest::Call::NET:
    sysNet(r0, r1);
    return;

  case guest::Call::SEM_OPEN:
    sysSemOpen(r0, r1, r2, machine.reg(Reg::ARG3));
    return;

  case guest::Call::SEM:
    sysSem(r0, r1);
    return;

  case guest::Call::KQUEUE:
    machine.setRet(kqueues.call(r0, r1));
    return;

  case guest::Call::THREAD_POINTER: // the native helper does it itself
    machine.setRet(machine.cpu().setThreadPointer(r0) ? 0 : -ENOSYS);
    return;

  case guest::Call::SYS_INFO:
    sysSysInfo(r0, r1, r2);
    return;

  // mrun_thread_ctl(op, thread, buffer, size): see Scheduler::control
  case guest::Call::THREAD_CONTROL:
    machine.sched.control(r0, r1, r2, machine.reg(Reg::ARG3));
    return;

  case guest::Call::EXTRAS:
    sysExtras(r0, r1);
    return;

  case guest::Call::DYLD:
    sysDyld(r0);
    return;

  case guest::Call::RENAME_FLAGS:
    sysRenameFlags(r0);
    return;

  case guest::Call::MACH_SESSION:
    sysMachSession(r0, r1);
    return;

  case guest::Call::SYSV_IPC:
    sysIpc(r0, r1);
    return;

  case guest::Call::WAIT:
    sysWait(r0, r1, r2);
    return;

  case guest::Call::PROCESS:
    sysProcess(r0, r1, r2);
    return;

  case guest::Call::FORK:
    sysFork(false);
    return;

  case guest::Call::VFORK:
    // The one place that decides whether vfork shares the memory. Green
    // threads: the other threads of the parent could not run meanwhile, and the
    // child could not wait for a lock that one of them holds.
    if (machine.cpu().canVfork() &&
        (machine.cpu().realThreads() || !machine.sched.multi())) {
      sysFork(true);
    } else {
      machine.setRet(-darwin::NOT_SUPPORTED);
    }

    return;

  case guest::Call::LEGACY_SPAWN:
    sysSpawnLegacy(r0, r1, r2);
    return;

  case guest::Call::EXECV:
  // execv (the original guest environment) and execve(path, argv, envp)
  case guest::Call::EXECVE: {
    try {
      std::vector<std::string> env;

      if (num == guest::Call::EXECV) {
        for (auto &kv : machine.options().env)
          if (kv.find('=') != std::string::npos)
            env.push_back(kv);
      } else {
        env = processEnv(r2);
      }

      // execve passes the signal mask and the ignored signals of the guest (two
      // uint32_t).
      SpawnAttr attr;
      uint32_t sig[2];

      if (num == guest::Call::EXECVE && machine.reg(Reg::ARG3) &&
          m.read(machine.reg(Reg::ARG3), sig, 8)) {
        attr.sigmask = sig[0];
        attr.sigignored = sig[1];
      }

      startProcess(true, m.path(r0), pointerVector(r1), env, nullptr,
                   num == guest::Call::EXECVE ? &attr : nullptr);
    } catch (std::system_error &e) {
      machine.setRet(-processError(e.code().value()));
    }

    return;
  }

  default:
    return memoryCall(num, r0, r1, r2);
  }
}
