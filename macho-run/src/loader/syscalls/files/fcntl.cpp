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

// fcntl(2) of the program with the commands and structures of Darwin.

#include "core/machine.h"
#include "syscalls/host.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
enum DarwinFcntl {
  DARWIN_F_DUP_FD = 0,
  DARWIN_F_GET_FD = 1,
  DARWIN_F_SET_FD = 2,
  DARWIN_F_GET_FL = 3,
  DARWIN_F_SET_FL = 4,
  DARWIN_F_GET_OWN = 5,
  DARWIN_F_SET_OWN = 6,
  DARWIN_F_GETLK = 7,
  DARWIN_F_SETLK = 8,
  DARWIN_F_SETLKW = 9,
  DARWIN_F_FLUSH_DATA = 40,
  DARWIN_F_RD_AHEAD = 45,
  DARWIN_F_NO_CACHE = 48,
  DARWIN_F_GET_PATH = 50,
  DARWIN_F_FULL_FSYNC = 51,
  DARWIN_F_PREALLOCATE = 42,
  DARWIN_F_GLOBAL_NO_CACHE = 55,
  DARWIN_F_NO_DIRECT = 62,
  DARWIN_F_DUP_FD_CLOEXEC = 67,
  DARWIN_F_BARRIER_FSYNC = 85,
  DARWIN_F_OFD_SETLK = 90,
  DARWIN_F_OFD_SETLKW = 91,
  DARWIN_F_OFD_GETLK = 92,
  DARWIN_F_GET_PATH_NO_FIRMLINK = 102,
};

// Darwin's struct flock: off_t start, off_t len, pid_t pid, short type, short
// whence.
struct DarwinFlock {
  int64_t start;
  int64_t len;
  int32_t pid;
  int16_t type;
  int16_t whence;
};

int hostLockType(int t) {
  return t == 1 ? F_RDLCK : t == 3 ? F_WRLCK : F_UNLCK;
}

int darwinLockType(int t) { return t == F_RDLCK ? 1 : t == F_WRLCK ? 3 : 2; }
} // namespace

// fcntl with the commands and flag values of Darwin. ARG is an integer or the
// address of a guest structure. INTERRUPTED: what Machine::blockingCall
// returned when a signal ended the wait for a lock. fcntl(F_PREALLOCATE) of a
// fstore_t: flags, position mode, offset, length and the number of bytes
// allocated. As on macOS, the space comes after what the file already has, and
// the size of the file does not change.
void Syscalls::preallocate(int fd, uint64_t store, bool &ok) {
  Memory &m = machine.mem();
  struct FStore {
    uint32_t flags;
    int32_t mode;
    int64_t offset, length, allocated;
  } s;
  const int fromPhysicalEnd = 3; // F_PEOFPOSMODE
  struct stat st;
  auto fail = [&](int e) {
    errno = e;
    ok = false;
  };

  if (!m.read(store, &s, sizeof s))
    return fail(EFAULT);

  if (fstat(fd, &st) < 0)
    return fail(errno);

  if (!S_ISREG(st.st_mode))
    return fail(S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode) ? ENOTSUP : EBADF);

  if (s.mode != fromPhysicalEnd || s.offset || s.length < 0)
    return fail(EINVAL);

  s.allocated = s.length;

  if (s.length) {
#if defined(__linux__) && defined(FALLOC_FL_KEEP_SIZE)
    const int64_t end = std::max<int64_t>(st.st_blocks * 512ll, st.st_size);

    if (s.length > INT64_MAX - end)
      return fail(EFBIG);

    if (machine.unlocked([&] {
          return fallocate(fd, FALLOC_FL_KEEP_SIZE, end, s.length);
        }) < 0) {
      return fail(errno == EOPNOTSUPP ? ENOTSUP : errno);
    }
#elif defined(__APPLE__)
    fstore_t host = {s.flags, F_PEOFPOSMODE, 0, s.length, 0};

    if (fcntl(fd, F_PREALLOCATE, &host) < 0)
      return fail(errno);
#else
    return fail(ENOTSUP); // no call that keeps the size of the file
#endif
  }

  m.mustStore(store + offsetof(FStore, allocated), &s.allocated,
              sizeof s.allocated);
}

void Syscalls::fcntlCall(int fd, int cmd, int64_t arg, int64_t &result,
                         bool &ok, int64_t &interrupted) {
  Memory &m = machine.mem();
  auto fail = [&](int e) {
    errno = e;
    ok = false;
  };

  // A standard descriptor that the guest has closed is as bad as any other.
  if (!descriptors.isOpen(fd))
    return fail(EBADF);

  switch (cmd) {
  case DARWIN_F_DUP_FD:
  // the host descriptor always has close-on-exec; the guest sees its own flag
  case DARWIN_F_DUP_FD_CLOEXEC: {
    int n = fcntl(fd, F_DUPFD_CLOEXEC, (int)arg);

    if (n < 0)
      return fail(errno);

    descriptors.duplicatedByFcntl(fd, n, cmd == DARWIN_F_DUP_FD_CLOEXEC);
    result = n;
    return;
  }

  case DARWIN_F_GET_FD:
    result = descriptors.closesOnExec(fd) ? 1 : 0;
    return;

  case DARWIN_F_SET_FD:
    descriptors.setCloseOnExec(fd, arg & 1);

    return;

  case DARWIN_F_GET_FL: {
    int f = fcntl(fd, F_GETFL);

    if (f < 0)
      return fail(errno);

    result = darwinStatusFlags(f);
    return;
  }

  case DARWIN_F_SET_FL: {
    int f = fcntl(fd, F_GETFL);

    if (f < 0)
      return fail(errno);

    f = (f & ~(O_APPEND | O_NONBLOCK | O_ASYNC)) | hostStatusFlags((int)arg);

    if (fcntl(fd, F_SETFL, f) < 0)
      return fail(errno);

    return;
  }

  case DARWIN_F_GET_OWN:
    result = fcntl(fd, F_GETOWN);

    if (result < 0)
      return fail(errno);

    return;

  case DARWIN_F_SET_OWN:
    if (fcntl(fd, F_SETOWN, (int)arg) < 0)
      return fail(errno);

    return;

  case DARWIN_F_GETLK:
  case DARWIN_F_SETLK:
  case DARWIN_F_SETLKW:
#ifdef F_OFD_SETLK
  case DARWIN_F_OFD_GETLK:
  case DARWIN_F_OFD_SETLK:
  case DARWIN_F_OFD_SETLKW:
#endif
  {
    DarwinFlock d;
    m.mustRead(arg, &d, sizeof d);

    if (d.type < 1 || d.type > 3 || d.whence < 0 || d.whence > 2)
      return fail(EINVAL);

    struct flock fl;
    memset(&fl, 0, sizeof fl);
    fl.l_type = hostLockType(d.type);
    fl.l_whence = d.whence;
    fl.l_start = d.start;
    fl.l_len = d.len;
    int hc, tryIt = F_SETLK;

    switch (cmd) {
    case DARWIN_F_GETLK:
      hc = F_GETLK;
      break;

    case DARWIN_F_SETLK:
      hc = F_SETLK;
      break;

    case DARWIN_F_SETLKW:
      hc = F_SETLKW;
      break;

#ifdef F_OFD_SETLK
    case DARWIN_F_OFD_GETLK:
      hc = F_OFD_GETLK;
      break;

    case DARWIN_F_OFD_SETLK:
      hc = F_OFD_SETLK;
      break;

    default:
      hc = F_OFD_SETLKW;
      tryIt = F_OFD_SETLK;
      break;
#endif
    }

    int rc;

    if (cmd == DARWIN_F_GETLK || cmd == DARWIN_F_SETLK) {
      rc = fcntl(fd, hc, &fl);
    } else if (int64_t g = machine.blockingCall(
                   true, rc, [&] { return fcntl(fd, hc, &fl); },
                   [&] { return fcntl(fd, tryIt, &fl); })) {
      interrupted = g;
      return;
    }

    if (rc < 0)
      return fail(errno);

    if (cmd == DARWIN_F_GETLK
#ifdef F_OFD_SETLK
        || cmd == DARWIN_F_OFD_GETLK
#endif
    ) {
      d.type = (int16_t)darwinLockType(fl.l_type);
      d.whence = (int16_t)fl.l_whence;
      d.start = fl.l_start;
      d.len = fl.l_len;
      d.pid = fl.l_type == F_UNLCK ? 0 : fl.l_pid;
      m.mustStore(arg, &d, sizeof d);
    }

    return;
  }

  case DARWIN_F_GET_PATH:
  case DARWIN_F_GET_PATH_NO_FIRMLINK: {
    std::string path;
    int e = machine.unlocked([&] { return hostDescriptorPath(fd, path); });

    if (e)
      return fail(e);

#ifndef __APPLE__
    // Linux marks the name of a removed file, Darwin gives the name alone.
    const std::string mark = " (deleted)";
    struct stat open, named;

    if (path.size() > mark.size() &&
        !path.compare(path.size() - mark.size(), mark.size(), mark) &&
        fstat(fd, &open) == 0 &&
        (stat(path.c_str(), &named) != 0 || named.st_dev != open.st_dev ||
         named.st_ino != open.st_ino)) {
      path.resize(path.size() - mark.size());
    }
#endif

    if (path.size() + 1 > 1024)
      return fail(ENAMETOOLONG);

    m.mustStore(arg, path.c_str(), path.size() + 1);
    return;
  }

  case DARWIN_F_FULL_FSYNC:
  case DARWIN_F_BARRIER_FSYNC:
#ifdef __APPLE__
    if (fcntl(fd, F_FULLFSYNC) < 0) {
#else
    if (machine.unlocked([&] { return fsync(fd); }) < 0) {
      struct stat st;

      if (errno == EINVAL && fstat(fd, &st) == 0)
        return fail(S_ISCHR(st.st_mode) ? ENODEV : EBADF);
#endif
      return fail(errno);
    }

    return;

  case DARWIN_F_FLUSH_DATA: // hints that do not change the result
  case DARWIN_F_RD_AHEAD:
  case DARWIN_F_NO_CACHE:
  case DARWIN_F_GLOBAL_NO_CACHE:
  case DARWIN_F_NO_DIRECT: {
    struct stat st;

    if (fstat(fd, &st) == 0 && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)))
      return fail(EBADF); // no vnodes

    return;
  }

  case DARWIN_F_PREALLOCATE:
    return preallocate(fd, (uint64_t)arg, ok);

  default: {
    // Darwin passes an unknown command of a vnode on to the file system:
    // ENOTTY. Pipes and sockets are no vnodes and fail with EBADF.
    struct stat st;

    if (cmd < 0)
      return fail(EINVAL);

    if (fstat(fd, &st) < 0)
      return fail(errno);

    return fail(S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) ? EBADF : ENOTTY);
  }
  }
}
