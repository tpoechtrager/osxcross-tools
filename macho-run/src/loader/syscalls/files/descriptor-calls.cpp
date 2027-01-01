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

// The calls that close, copy and use descriptors, and pipe
// (descriptor-calls.h). open() is in open-calls.cpp.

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

} // namespace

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
