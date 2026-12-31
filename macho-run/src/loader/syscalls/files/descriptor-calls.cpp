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

// The calls that open, close, copy and use descriptors (descriptor-calls.h).

#include "syscalls/files/descriptor-calls.h"
#include "core/machine.h"
#include "support/fds.h"
#include "support/path.h"
#include "syscalls/host.h"
#include "syscalls/iov.h"
#include "syscalls/system-version.h"
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
// Whether a read failed because nobody has the terminal of a pty master open.
// Linux reports EIO, Darwin the end of the file.
bool terminalClosed(int fd) {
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
bool regularFile(int fd) {
  struct stat st;
  return fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
}
} // namespace

int64_t DescriptorCalls::open(uint64_t pathAddress, uint64_t flags,
                              uint64_t mode, bool errorNumber) {
  std::string path = machine.mem().path(pathAddress);
  int fd = openHost(AT_FDCWD, path.c_str(), flags, mode);

  if (fd < 0)
    return errorNumber ? -fileError(-fd) : -1;

  return fd;
}

int DescriptorCalls::openHost(int dirfd, const char *path, uint64_t flags,
                              uint64_t mode) {
  int hf = hostOpenFlags(flags);
#ifdef __linux__
  if (flags & darwin::SYMLINK) // the link itself
    hf = O_PATH | O_NOFOLLOW;
#endif
  if (isClosedFdPath(path))
    return -EBADF;

  // O_SHLOCK, O_EXLOCK: locked at once
  const bool locks = flags & (darwin::SHARED_LOCK | darwin::EXCLUSIVE_LOCK);

  // not after the open, which may create or empty the file
  if (locks && !(flags & darwin::NON_BLOCK))
    calls.beforeWait();

  std::string readable;

  if ((hf & O_ACCMODE) == O_RDONLY && !(hf & (O_CREAT | O_TRUNC))) {
    readable = hostPathToRead(path);
    path = readable.c_str();
  }

  bool slash = false;
  int fd;

  if (isSystemVersionPath(path, &slash)) {
    fd = slash ? -ENOTDIR : openSystemVersion(hostOpenFlags(flags));

    if (fd < 0)
      return fd;
  } else {
    fd = openFile(dirfd, path, hf, mode);

    if (fd < 0)
      return fd;
  }

  if (locks) {
    if (int error = lockOpened(fd, hf, flags))
      return error;
  }

  descriptors.add(fd, flags & darwin::CLOSE_ON_EXEC);

  return fd;
}

int DescriptorCalls::openFile(int dirfd, const char *path, int hf,
                              uint64_t mode) {
  auto openIt = [&] {
    return openat(dirfd, path, hf | O_CLOEXEC, (mode_t)(mode & 07777));
  };
  struct stat st;
  int fd;
  bool fifo = false;

  // Other opens can block too, on a slow file system. One that changes
  // nothing takes the lock only once.
  const bool changes = (hf & O_ACCMODE) != O_RDONLY || (hf & O_TRUNC);
  auto look = [&] {
    fifo = !(hf & O_NONBLOCK) && fstatat(dirfd, path, &st, 0) == 0 &&
           S_ISFIFO(st.st_mode);
    return fifo || changes ? -1 : openIt();
  };

  fd = changes ? look() : machine.unlocked(look);

  // The open of a FIFO waits for the other end, which may be another thread
  // of the program.
  if (fifo) {
    if (int64_t g = machine.blockingCall(true, fd, openIt))
      return (int)g;
  } else if (changes) {
    if (!calls.privateMaps.empty() && fstatat(dirfd, path, &st, 0) == 0) {
      calls.beforeWriting(st);

      if (hf & O_TRUNC)
        calls.beforeCut(st, 0);
    }

    fd = machine.unlocked(openIt);

    if (hf & O_TRUNC)
      machine.mem().filesCut();
  }

  fd = programFd(fd);

  if (fd < 0) {
#ifdef __FreeBSD__
    // O_NOFOLLOW on a link fails with EMLINK there.
    if (errno == EMLINK && (hf & O_NOFOLLOW))
      return -ELOOP;
#endif
    return -errno;
  }

  return fd;
}

int DescriptorCalls::lockOpened(int fd, int hf, uint64_t flags) {
  int op = (flags & darwin::EXCLUSIVE_LOCK) ? LOCK_EX : LOCK_SH;

  if (flags & darwin::NON_BLOCK)
    op |= LOCK_NB;

  // A signal can end the wait for the lock. With O_EXCL, a restarted call
  // would fail because the file exists.
  int rc;
  calls.willNotBlock = op & LOCK_NB;

  if (int64_t g = machine.blockingCall(!(hf & O_EXCL), rc,
                                       [&] { return flock(fd, op); })) {
    ::close(fd);
    return (int)g;
  }

  if (rc < 0) {
    int e = errno;
    ::close(fd);
    return -e;
  }

  return 0;
}

int64_t DescriptorCalls::close(int fd) {
  // The standard descriptors are not in the table, but the guest may close
  // them (minigzip does).
  if (descriptors.isOpen(fd)) {
    machine.sigs.closing(fd);
    kqueues.closed(fd);
    descriptors.closed(fd);

    // The descriptor is gone whatever close reports, but an error such as EIO
    // reaches the guest.
    return ::close(fd) == 0 ? 0 : -fileError(errno);
  } else {
    return -darwin::BAD_DESCRIPTOR;
  }
}

int64_t DescriptorCalls::read(int fd, uint64_t buffer, uint64_t count,
                              bool vectored) {
  if (descriptors.belongsToLoader(fd))
    return -darwin::BAD_DESCRIPTOR;

  // as Darwin; size_t of a 32-bit macho-run would also cut it off
  if (!vectored && count > INT_MAX)
    return -darwin::INVALID_ARGUMENT;

  bool socket = descriptors.isSocket(fd);

  calls.beforeTransfer(fd, false, 0);

  HostIov iov;

  if (vectored ? !count || !iov.load(machine, buffer, count, true)
               : !iov.add(machine.mem(), buffer, count, true)) {
    return iov.fault ? -fileError(EFAULT) : -darwin::INVALID_ARGUMENT;
  }

  ssize_t n = 0;

  auto readIt = [&] { return readv(fd, iov.data(), iov.count()); };
  Signals::FdWait closable(machine.sigs, fd);

  if (iov.count() && regularFile(fd)) {
    machine.promptCall(n, readIt);
  } else if (iov.count()) {
    if (int64_t g = machine.blockingCall(true, n, readIt))
      return g;
  }

  if (n < 0 && (closable.closed() ? closable.closedPipe()
                : socket          ? unixStreamReset(fd)
                                  : terminalClosed(fd))) {
    n = 0;
  }

  if (n < 0)
    return -(socket ? socketError(errno) : fileError(errno));

  return iov.filled(n) ? n : -fileError(EFAULT);
}

int64_t DescriptorCalls::write(int fd, uint64_t buffer, uint64_t count,
                               bool vectored) {
  if (descriptors.belongsToLoader(fd))
    return -darwin::BAD_DESCRIPTOR;

  // as Darwin; size_t of a 32-bit macho-run would also cut it off
  if (!vectored && count > INT_MAX)
    return -darwin::INVALID_ARGUMENT;

  bool socket = descriptors.isSocket(fd);

  HostIov iov;

  if (vectored ? !count || !iov.load(machine, buffer, count, false)
               : !iov.add(machine.mem(), buffer, count, false)) {
    return iov.fault ? -fileError(EFAULT) : -darwin::INVALID_ARGUMENT;
  }

  calls.beforeTransfer(fd, true, iov.total());
  ssize_t n;

  // Without a byte to write, writev does not reach the file, so an empty
  // datagram would be lost.
  const bool noWait = socket && sendsNoWait(fd);
  auto writeIt = [&](size_t done) -> ssize_t {
    if (noWait) {
      msghdr h = {};
      h.msg_iov = iov.data();
      h.msg_iovlen = iov.count();
      return sendmsg(fd, &h, MSG_DONTWAIT);
    }

    if (done) {
      std::vector<iovec> rest = iov.rest(done);
      return writev(fd, rest.data(), (int)rest.size());
    }

    return iov.count() ? writev(fd, iov.data(), iov.count())
                       : ::write(fd, "", 0);
  };

  Signals::FdWait closable(machine.sigs, fd);

  // A write to a full pipe blocks.
  if (regularFile(fd))
    machine.promptCall(n, [&] { return writeIt(0); });
  else if (int64_t g = machine.blockingTransfer(n, iov.total(), writeIt))
    return g;

  return finishWrite(fd, n, socket, noWait, closable);
}

int64_t DescriptorCalls::finishWrite(int fd, ssize_t n, bool socket,
                                     bool noWait,
                                     const Signals::FdWait &closable) {
  if (n < 0 && noWait && errno == EAGAIN)
    errno = ENOBUFS;

  if (n > 0)
    kqueues.wrote(fd);

  if (n < 0 && socket && sendReset(fd))
    errno = EPIPE;

  if (n < 0 && closable.closedPipe())
    errno = EPIPE;

  if (n < 0 && errno == EPIPE) {
    if (socket && neverConnected(fd))
      return -darwin::NOT_CONNECTED;

    calls.brokenPipe(fd);
    errno = EPIPE; // neverConnected() asks the socket for its peer
  }

  // sockets: EOPNOTSUPP is 102
  return n < 0 ? -(socket ? socketError(errno) : fileError(errno)) : n;
}

int64_t DescriptorCalls::seek(int fd, uint64_t second, uint64_t third,
                              uint64_t fourth) {
  if (descriptors.belongsToLoader(fd))
    return -darwin::BAD_DESCRIPTOR;

  int64_t off;
  uint64_t whence;

  if (machine.arch().reg64) {
    off = (int64_t)second;
    whence = third;
  } else {
    off = (int64_t)(third | (fourth << 32));
    whence = second;
  }

// not on OpenBSD, where lseek then fails with EINVAL
#ifdef SEEK_HOLE
  // Darwin's SEEK_HOLE and SEEK_DATA, the other way round on Linux
  if (whence == 3 || whence == 4)
    whence = whence == 3 ? SEEK_HOLE : SEEK_DATA;
#endif

  off_t pos = ::lseek(fd, off, (int)whence);

  if (pos < 0)
    pos = -fileError(errno);

  return pos;
}

int64_t DescriptorCalls::dup2(int from, int to) {
  if (descriptors.belongsToLoader(from) || to < 0)
    return -EBADF;

  if (from != to) {
    machine.sigs.closing(to);
    kqueues.replacing(to);
  }

  int r = ::dup2(from, to);

  // Linux: another thread opens a file and has the number TO already. That is
  // over soon, unless it is a FIFO.
  for (int i = 0; r < 0 && errno == EBUSY && i < 100; i++) {
    usleep(50);
    r = ::dup2(from, to);
  }

  if (r < 0) {
    const int error = processError(errno);

    if (from != to)
      kqueues.replacing(to, true);

    return -error;
  }

  if (from != to)
    kqueues.closed(to);

  descriptors.duplicatedByDup2(from, to);
  return to;
}

int64_t DescriptorCalls::pipe(uint64_t address) {
  int fds[2];
#ifdef __APPLE__ // no pipe2
  int rc = ::pipe(fds);

  if (rc == 0) {
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  }
#else
  int rc = pipe2(fds, O_CLOEXEC);
#endif

  if (rc < 0)
    return -processError(errno);

  int32_t out[2] = {fds[0], fds[1]};

  if (!machine.mem().store(address, out, 8)) {
    ::close(fds[0]);
    ::close(fds[1]);
    return -EFAULT;
  }

  descriptors.add(fds[0], false);
  descriptors.add(fds[1], false);
  return 0;
}
