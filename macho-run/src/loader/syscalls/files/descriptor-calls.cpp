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
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/iov.h"
#include "syscalls/network/errors.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

// The Darwin forms of the calls and their results are described in the header.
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

#ifdef __linux__
// The file of descriptor 'fd', even when it has been renamed or removed.
std::string descriptorPath(int fd) {
  return "/proc/self/fd/" + std::to_string(fd);
}
#endif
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
  // O_SYMLINK of Darwin opens a symbolic link itself.
#ifdef __linux__
  if (flags & darwin::SYMLINK)
    hf = O_PATH | O_NOFOLLOW;
#endif
  if (isClosedFdPath(path))
    return -EBADF;

  // O_SHLOCK and O_EXLOCK of Darwin lock the file as part of the open. Linux
  // has no such flags, so the flock follows the open.
  const bool locks = flags & (darwin::SHARED_LOCK | darwin::EXCLUSIVE_LOCK);

  // With green threads, a call that may wait for the lock starts again on a
  // worker. That has to happen before the open, which may create the file.
  if (locks && !(flags & darwin::NON_BLOCK))
    calls.beforeWait();

  // An open that only reads may go to another file of the host, such as the
  // root certificates (hostPathToRead).
  std::string readable;

  if ((hf & O_ACCMODE) == O_RDONLY && !(hf & (O_CREAT | O_TRUNC))) {
    readable = hostPathToRead(path);
    path = readable.c_str();
  }

  // A file that is to be locked is cut once the lock is there (cutLocked).
  // Only Linux can cut it through a descriptor that only reads.
  bool cut = locks && (hf & O_TRUNC);
#ifndef __linux__
  cut = cut && (hf & O_ACCMODE) != O_RDONLY;
#endif

  bool slash = false;
  int fd;

  // SystemVersion.plist is a file that the loader makes up.
  if (isSystemVersionPath(path, &slash)) {
    fd = slash ? -ENOTDIR : openSystemVersion(hostOpenFlags(flags));
    cut = false;

    if (fd < 0)
      return fd;
  } else {
    const int flagsOfOpen = cut ? hf & ~O_TRUNC : hf;

    // A read-only open with O_CREAT needs no permission to write a file that it
    // creates, and one to empty a file that exists (mayNotCut).
    if (cut && (hf & O_CREAT) && (hf & O_ACCMODE) == O_RDONLY) {
      bool created = false;
      fd = openToCut(dirfd, path, flagsOfOpen, mode, created);
      cut = !created;
    } else {
      fd = openFile(dirfd, path, flagsOfOpen, mode, locks);
    }

    if (fd < 0)
      return fd;
  }

  if (locks) {
    if (int error = lockOpened(fd, hf, flags, cut))
      return error;
  }

  // The host descriptor has FD_CLOEXEC. The flag of the program is kept in the
  // table.
  descriptors.add(fd, flags & darwin::CLOSE_ON_EXEC);

  return fd;
}

int DescriptorCalls::openToCut(int dirfd, const char *path, int hf,
                               uint64_t mode, bool &created) {
  int fd = openFile(dirfd, path, hf | O_EXCL, mode, /*locks=*/true);
  created = fd >= 0;

  if (fd == -EEXIST && !(hf & O_EXCL)) {
    // O_EXCL does not follow a link, whose file may be missing.
    struct stat st;
    const bool missing = fstatat(dirfd, path, &st, 0) != 0 && errno == ENOENT;
    fd = openFile(dirfd, path, hf, mode, /*locks=*/true);
    created = missing && fd >= 0;
  }

  return fd;
}

int DescriptorCalls::openFile(int dirfd, const char *path, int hf,
                              uint64_t mode, bool locks) {
  // With a lock to take, the loader keeps its own lock from the open until the
  // number is reserved (lockOpened): dup2() of another thread onto the number
  // would put its file there, which would then be locked and cut. Such an open
  // must not wait, so it is non-blocking.
  const bool noWait = locks && !(hf & O_NONBLOCK);
  auto openIt = [&] {
    const int opened =
        openat(dirfd, path, hf | O_CLOEXEC | (noWait ? O_NONBLOCK : 0),
               (mode_t)(mode & 07777));

    if (opened >= 0 && noWait)
      fcntl(opened, F_SETFL, fcntl(opened, F_GETFL) & ~O_NONBLOCK);

    return opened;
  };
  struct stat st;
  int fd;
  bool fifo = false;

  // Whether the path is a FIFO decides how to open it.
  // Other opens can block too, on a slow file system. One that changes
  // nothing takes the lock only once.
  const bool changes = (hf & O_ACCMODE) != O_RDONLY || (hf & O_TRUNC);
  auto look = [&] {
    fifo = !(hf & O_NONBLOCK) && fstatat(dirfd, path, &st, 0) == 0 &&
           S_ISFIFO(st.st_mode);
    return fifo || changes || locks ? -1 : openIt();
  };

  fd = changes || locks ? look() : unlocked(machine, look);

  // The open of a FIFO waits for the other end, which may be another thread
  // of the program.
  if (fifo) {
    if (int64_t g = blockingCall(machine, true, fd, openIt))
      return (int)g;
  } else if (changes || locks) {
    // Private mappings of this file keep their contents, as on macOS
    // (beforeWriting, beforeCut).
    if (calls.space.hasPrivateMaps() && fstatat(dirfd, path, &st, 0) == 0) {
      calls.space.beforeWriting(st);

      if (hf & O_TRUNC)
        calls.space.beforeCut(st, 0);
    }

    fd = locks ? openIt() : unlocked(machine, openIt);

    if (hf & O_TRUNC)
      machine.mem().filesCut();
  }

  // A call without the lock of the loader can return a number beyond the limit
  // of the program (programFd).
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

int DescriptorCalls::lockOpened(int fd, int hf, uint64_t flags, bool cut) {
  int op = (flags & darwin::EXCLUSIVE_LOCK) ? LOCK_EX : LOCK_SH;

  if (flags & darwin::NON_BLOCK)
    op |= LOCK_NB;

  struct stat st = {};
  int error = fstat(fd, &st) ? errno : 0;

  // Darwin locks no FIFO.
  if (!error && S_ISFIFO(st.st_mode))
    error = EOPNOTSUPP;

  if (!error && cut)
    error = mayNotCut(fd, hf, st);

  if (!error) {
    // A signal can end the wait for the lock. With O_EXCL, a restarted call
    // would fail because the file exists.
    int rc;
    calls.willNotBlock = op & LOCK_NB;
    descriptors.reserve(fd);
    const int64_t g = blockingCall(machine, !(hf & O_EXCL), rc,
                                   [&] { return flock(fd, op); });
    error = !g && rc < 0 ? errno : 0;

    if (!g && !error && cut && S_ISREG(st.st_mode))
      error = cutLocked(fd, hf);

    descriptors.release(fd);

    if (g) {
      ::close(fd);
      return (int)g;
    }
  }

  if (error) {
    ::close(fd);
    return -error;
  }

  return 0;
}

int DescriptorCalls::mayNotCut(int fd, int hf, const struct stat &st) {
  if (S_ISDIR(st.st_mode))
    return EISDIR;

  // The open has checked the permission to write, except with O_RDONLY.
#ifdef __linux__
  if ((hf & O_ACCMODE) == O_RDONLY && S_ISREG(st.st_mode) &&
      faccessat(AT_FDCWD, descriptorPath(fd).c_str(), W_OK, AT_EACCESS)) {
    return errno;
  }
#else
  (void)fd;
  (void)hf;
#endif

  return 0;
}

int DescriptorCalls::cutLocked(int fd, int hf) {
  // Private mappings of the file keep their contents (beforeWriting,
  // beforeCut). The file may have changed while the call waited for the lock.
  struct stat st;

  if (calls.space.hasPrivateMaps() && fstat(fd, &st) == 0) {
    calls.space.beforeWriting(st);
    calls.space.beforeCut(st, 0);
  }

  const int rc = unlocked(machine, [&] {
#ifdef __linux__
    if ((hf & O_ACCMODE) == O_RDONLY)
      return truncate(descriptorPath(fd).c_str(), 0);
#else
    (void)hf;
#endif
    return ftruncate(fd, 0);
  });
  const int error = rc ? errno : 0;
  machine.mem().filesCut();

  return error;
}

int64_t DescriptorCalls::close(int fd) {
  // The standard descriptors are not in the table, but the program may close
  // them (minigzip does).
  if (descriptors.isOpen(fd)) {
    // On Darwin, a close ends the waits of other threads for the descriptor, a
    // kqueue ends and the events of the descriptor go away.
    machine.signals().closing(fd);
    kqueues.closed(fd);
    descriptors.closed(fd);

    // The descriptor is gone whatever close reports, but an error such as EIO
    // reaches the program.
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

  // With green threads, a read that would wait starts again on a worker. This
  // is decided before anything is read from the program.
  calls.beforeTransfer(fd, false, 0);

  HostIov iov;

  if (vectored ? !count || !iov.load(machine, buffer, count, true)
               : !iov.add(machine.mem(), buffer, count, true)) {
    return iov.fault ? -fileError(EFAULT) : -darwin::INVALID_ARGUMENT;
  }

  ssize_t n = 0;

  auto readIt = [&] { return readv(fd, iov.data(), iov.count()); };
  // Another thread of the program can close 'fd' while this one waits.
  Signals::FdWait closable(machine.signals(), fd);

  if (iov.count() && regularFile(fd)) {
    promptCall(machine, n, readIt);
  } else if (iov.count()) {
    if (int64_t g = blockingCall(machine, true, n, readIt))
      return g;
  }

  // Errors of the host that are the end of the stream on Darwin: the other end
  // of a pipe or socket closed it during the wait, a Unix stream socket whose
  // peer left data unread, a pty master whose terminal nobody has open.
  if (n < 0 && (closable.closed() ? closable.closedPipe()
                : socket          ? unixStreamReset(fd)
                                  : terminalClosed(fd))) {
    n = 0;
  }

  // Errors of sockets have other numbers on Darwin than those of files.
  if (n < 0)
    return -(socket ? socketError(errno) : fileError(errno));

  // The host has filled a copy where it could not use the memory of the
  // program.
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

  // With green threads, a write that would wait starts again on a worker.
  calls.beforeTransfer(fd, true, iov.total());
  ssize_t n;

  // Without a byte to write, writev does not reach the file, so an empty
  // datagram would be lost.
  const bool noWait = socket && sendsNoWait(fd);
  // The call of the host, from byte 'done' on: a signal for another thread can
  // cut a blocking write short (blockingTransfer).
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

  Signals::FdWait closable(machine.signals(), fd);

  // A write to a full pipe blocks.
  if (regularFile(fd))
    promptCall(machine, n, [&] { return writeIt(0); });
  else if (int64_t g = blockingTransfer(machine, n, iov.total(), writeIt))
    return g;

  return finishWrite(fd, n, socket, noWait, closable);
}

int64_t DescriptorCalls::finishWrite(int fd, ssize_t n, bool socket,
                                     bool noWait,
                                     const Signals::FdWait &closable) {
  // Turns the errno of the host into that of Darwin, step by step: a later step
  // looks at what an earlier one set.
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

  // for sockets, EOPNOTSUPP is 102 on Darwin
  return n < 0 ? -(socket ? socketError(errno) : fileError(errno)) : n;
}

int64_t DescriptorCalls::seek(int fd, uint64_t second, uint64_t third,
                              uint64_t fourth) {
  if (descriptors.belongsToLoader(fd))
    return -darwin::BAD_DESCRIPTOR;

  int64_t off;
  uint64_t whence;

  // On 32 bits the runtime passes off_t in the third and fourth register and
  // 'whence' in the second.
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

  // dup2() waits until the open() that reserves 'to' is done, as on Darwin.
  while (descriptors.isReserved(to)) {
    int rc;

    if (int64_t g =
            blockingCall(machine, true, rc, [] { return usleep(1000); }))
      return g;
  }

  // Another thread may have closed 'from' during the wait, and a descriptor of
  // the loader may have its number for a moment.
  if (descriptors.belongsToLoader(from))
    return -EBADF;

  // What 'to' was ends as with close(): waits for it and a kqueue. The kqueues
  // are told before the call, and again if it fails.
  if (from != to) {
    machine.signals().closing(to);
    kqueues.replacing(to);
  }

  int r = ::dup2(from, to);

  // Linux fails with EBUSY while another thread is opening a file that will get
  // the number 'to'. Darwin has no such error. The open ends soon, unless it
  // waits for the other end of a FIFO, so give up after 5 ms.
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
  // Both ends are host descriptors with FD_CLOEXEC, as after open(). The
  // program gets them without the flag.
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
