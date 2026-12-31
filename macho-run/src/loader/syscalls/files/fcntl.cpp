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

// fcntl (fcntl.h) with its record locks and F_PREALLOCATE, and the flock and
// fsync of FILE_OP (file-at.h). The table of descriptors is in descriptors.h.

#include "syscalls/files/fcntl.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-at.h"
#include "syscalls/files/host-stat.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
// The commands of fcntl in sys/fcntl.h of Darwin.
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
// whence. The types are F_RDLCK 1, F_UNLCK 2 and F_WRLCK 3.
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

// The command of the host for F_GETLK, F_SETLK, F_SETLKW and their F_OFD_
// forms. 'tryCommand' is the one that does not wait.
int hostLockCommand(int command, int &tryCommand) {
  int hc;

  switch (command) {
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
    tryCommand = F_OFD_SETLK;
    break;
#endif
  }

  return hc;
}
} // namespace

int64_t FcntlCall::run() {
  // A standard descriptor that the program has closed is as bad as any other.
  if (!descriptors.isOpen(fd))
    return fail(EBADF);

  switch (command) {
  case DARWIN_F_DUP_FD:
  // the host descriptor always has close-on-exec; the program sees its own flag
  case DARWIN_F_DUP_FD_CLOEXEC:
    return duplicate();

  case DARWIN_F_GET_FD:
    value = descriptors.closesOnExec(fd) ? 1 : 0;
    return 0;

  case DARWIN_F_SET_FD:
    descriptors.setCloseOnExec(fd, argument & 1);
    return 0;

  case DARWIN_F_GET_FL:
    return getStatusFlags();

  case DARWIN_F_SET_FL:
    return setStatusFlags();

  case DARWIN_F_GET_OWN:
    return getOwner();

  case DARWIN_F_SET_OWN:
    return setOwner();

  case DARWIN_F_GETLK:
  case DARWIN_F_SETLK:
  case DARWIN_F_SETLKW:
#ifdef F_OFD_SETLK
  case DARWIN_F_OFD_GETLK:
  case DARWIN_F_OFD_SETLK:
  case DARWIN_F_OFD_SETLKW:
#endif
    return recordLock();

  case DARWIN_F_GET_PATH:
  case DARWIN_F_GET_PATH_NO_FIRMLINK:
    return getPath();

  case DARWIN_F_FULL_FSYNC:
  case DARWIN_F_BARRIER_FSYNC:
    return fullSync();

  case DARWIN_F_FLUSH_DATA: // hints that do not change the result
  case DARWIN_F_RD_AHEAD:
  case DARWIN_F_NO_CACHE:
  case DARWIN_F_GLOBAL_NO_CACHE:
  case DARWIN_F_NO_DIRECT:
    return cacheHint();

  case DARWIN_F_PREALLOCATE:
    return preallocate((uint64_t)argument);

  default:
    return unknownCommand();
  }
}

int64_t FcntlCall::fail(int hostErrno) { return fileError(hostErrno); }

int64_t FcntlCall::duplicate() {
  int n = fcntl(fd, F_DUPFD_CLOEXEC, (int)argument);

  if (n < 0)
    return fail(errno);

  descriptors.duplicatedByFcntl(fd, n, command == DARWIN_F_DUP_FD_CLOEXEC);
  value = n;
  return 0;
}

int64_t FcntlCall::getStatusFlags() {
  int f = fcntl(fd, F_GETFL);

  if (f < 0)
    return fail(errno);

  value = darwinStatusFlags(f);
  return 0;
}

int64_t FcntlCall::setStatusFlags() {
  int f = fcntl(fd, F_GETFL);

  if (f < 0)
    return fail(errno);

  f = (f & ~(O_APPEND | O_NONBLOCK | O_ASYNC)) | hostStatusFlags((int)argument);

  if (fcntl(fd, F_SETFL, f) < 0)
    return fail(errno);

  return 0;
}

int64_t FcntlCall::getOwner() {
  value = fcntl(fd, F_GETOWN);

  if (value < 0)
    return fail(errno);

  return 0;
}

int64_t FcntlCall::setOwner() {
  if (fcntl(fd, F_SETOWN, (int)argument) < 0)
    return fail(errno);

  return 0;
}

int64_t FcntlCall::recordLock() {
  Memory &m = machine.mem();
  DarwinFlock d;
  m.mustRead(argument, &d, sizeof d);

  if (d.type < 1 || d.type > 3 || d.whence < 0 || d.whence > 2)
    return fail(EINVAL);

  struct flock fl;
  memset(&fl, 0, sizeof fl);
  fl.l_type = hostLockType(d.type);
  fl.l_whence = d.whence;
  fl.l_start = d.start;
  fl.l_len = d.len;
  int tryIt = F_SETLK;
  const int hc = hostLockCommand(command, tryIt);

  // F_SETLKW waits. Green threads first try the command that does not.
  int rc;

  if (command == DARWIN_F_GETLK || command == DARWIN_F_SETLK) {
    rc = fcntl(fd, hc, &fl);
  } else if (int64_t g = blockingCall(
                 machine, true, rc, [&] { return fcntl(fd, hc, &fl); },
                 [&] { return fcntl(fd, tryIt, &fl); })) {
    return -g;
  }

  if (rc < 0)
    return fail(errno);

  // F_GETLK returns the lock that is in the way, or F_UNLCK.
  if (command == DARWIN_F_GETLK
#ifdef F_OFD_SETLK
      || command == DARWIN_F_OFD_GETLK
#endif
  ) {
    d.type = (int16_t)darwinLockType(fl.l_type);
    d.whence = (int16_t)fl.l_whence;
    d.start = fl.l_start;
    d.len = fl.l_len;
    d.pid = fl.l_type == F_UNLCK ? 0 : fl.l_pid;
    m.mustStore(argument, &d, sizeof d);
  }

  return 0;
}

int64_t FcntlCall::getPath() {
  Memory &m = machine.mem();
  std::string path;
  int e = unlocked(machine, [&] { return hostDescriptorPath(fd, path); });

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

  m.mustStore(argument, path.c_str(), path.size() + 1);
  return 0;
}

// Both ask the drive to write its cache. A Linux host has fsync() for it.
int64_t FcntlCall::fullSync() {
#ifdef __APPLE__
  if (fcntl(fd, F_FULLFSYNC) < 0) {
#else
  if (unlocked(machine, [&] { return fsync(fd); }) < 0) {
    struct stat st;

    if (errno == EINVAL && fstat(fd, &st) == 0)
      return fail(S_ISCHR(st.st_mode) ? ENODEV : EBADF);
#endif
    return fail(errno);
  }

  return 0;
}

int64_t FcntlCall::cacheHint() {
  struct stat st;

  if (fstat(fd, &st) == 0 && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)))
    return fail(EBADF); // no vnodes

  return 0;
}

int64_t FcntlCall::unknownCommand() {
  // Darwin passes an unknown command of a vnode on to the file system:
  // ENOTTY. Pipes and sockets are no vnodes and fail with EBADF.
  struct stat st;

  if (command < 0)
    return fail(EINVAL);

  if (fstat(fd, &st) < 0)
    return fail(errno);

  return fail(S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) ? EBADF : ENOTTY);
}

// fcntl(fd, F_PREALLOCATE, fstore_t *): flags, position mode, offset, length
// and the number of bytes allocated, which is returned in the last field. As on
// macOS, the space comes after what the file already has, and the size of the
// file does not change.
int64_t FcntlCall::preallocate(uint64_t store) {
  Memory &m = machine.mem();
  struct FStore {
    uint32_t flags;
    int32_t mode;
    int64_t offset, length, allocated;
  } s;
  const int fromPhysicalEnd = 3; // F_PEOFPOSMODE
  struct stat st;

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

    if (unlocked(machine, [&] {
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

  return 0;
}

// flock(fd, operation) with the values of Darwin, which are those of Linux.
int64_t FileAt::lockFile(int64_t fd, int64_t operation) {
  int descriptor = (int)fd;

  if (!descriptors.mayBeUsed(descriptor))
    return darwin::BAD_DESCRIPTOR;

  // Darwin tests LOCK_UN first, then LOCK_EX, then LOCK_SH; an operation with
  // none of them is EBADF.
  int how = (int)operation, op = how & LOCK_NB;

  if (how & LOCK_UN)
    op |= LOCK_UN;
  else if (how & LOCK_EX)
    op |= LOCK_EX;
  else if (how & LOCK_SH)
    op |= LOCK_SH;
  else
    return darwin::BAD_DESCRIPTOR;

  int rc;

  if (op & (LOCK_NB | LOCK_UN)) {
    rc = flock(descriptor, op);
  } else if (int64_t g = blockingCall(
                 machine, true, rc, [&] { return flock(descriptor, op); },
                 [&] { return flock(descriptor, op | LOCK_NB); })) {
    return -g;
  }

  return check(rc == 0);
}

// fsync(fd), fdatasync(fd) and fcntl(fd, F_FULLFSYNC).
int64_t FileAt::syncFile(int64_t fd, int64_t kind) {
  int descriptor = (int)fd;

  if (!descriptors.mayBeUsed(descriptor))
    return darwin::BAD_DESCRIPTOR;

  bool ok = true;

#ifdef __APPLE__
  ok = unlocked(machine, [&] {
         return kind == 2 ? fcntl(descriptor, F_FULLFSYNC) : fsync(descriptor);
       }) == 0;
#else
  ok = unlocked(machine, [&] {
         return kind == 1 ? fdatasync(descriptor) : fsync(descriptor);
       }) == 0;

  // Linux refuses devices such as /dev/null, Darwin has nothing to do for
  // them.
  struct stat st;

  if (!ok && errno == EINVAL && fstat(descriptor, &st) == 0) {
    ok = S_ISCHR(st.st_mode);
    errno = EINVAL;
  }
#endif

  return check(ok);
}
