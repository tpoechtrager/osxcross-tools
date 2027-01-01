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

// The operations of FILE_OP from 32 on (file-at.h): the calls with a directory
// descriptor, fchdir and umask. fcntl, flock and fsync are in fcntl.cpp,
// statfs in file-system.cpp, stat in file-info.cpp.

#include "syscalls/files/file-at.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptor-calls.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/fcntl.h"
#include "syscalls/files/host-stat.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
// The operations of FILE_OP (file-operations.cpp) from 32 on, numbered as in
// macho-runtime/libc/file/file-fs.c. class FileAt (file-at.h) describes the
// request block.
enum class AtOp : int64_t {
  OPENAT = 32,
  MKDIRAT = 33,
  UNLINKAT = 34,
  RENAMEAT = 35,
  SYMLINKAT = 36,
  READLINKAT = 37,
  LINKAT = 38,
  FCHMODAT = 39,
  FCHOWNAT = 40,
  UTIMENSAT = 41,
  FACCESSAT = 42,
  FCNTL = 43,
  FLOCK = 44,
  FSYNC = 45,
  STATFS = 46,
  FCHDIR = 47,
  UMASK = 48,
  MKFIFOAT = 49,
};

// The AT_ flags of Darwin as those of the host.
int hostAtFlags(int flags) {
  int hf = 0;

  if (flags & darwin::SYMLINK_NO_FOLLOW)
    hf |= AT_SYMLINK_NOFOLLOW;

#ifdef AT_SYMLINK_FOLLOW
  if (flags & darwin::SYMLINK_FOLLOW)
    hf |= AT_SYMLINK_FOLLOW;
#endif

  if (flags & darwin::REMOVE_DIR)
    hf |= AT_REMOVEDIR;

#ifdef AT_EACCESS
  if (flags & darwin::EACCESS)
    hf |= AT_EACCESS;
#endif

  return hf;
}
} // namespace

int64_t FileAt::run() {
  const auto op = static_cast<AtOp>(words[0]);
  const int64_t fd = words[1], a = words[2], b = words[3], c = words[4],
                d = words[5];
  int64_t status;

  switch (op) {
  case AtOp::OPENAT: // openat(fd, path = a, flags = b, mode = c)
    status = openAt(fd, a, b, c);
    break;

  case AtOp::MKDIRAT: // mkdirat(fd, path = a, mode = c)
    status = makeDirectory(fd, a, c);
    break;

  case AtOp::MKFIFOAT: // mkfifoat(fd, path = a, mode = c)
    status = makeFifo(fd, a, c);
    break;

  case AtOp::UNLINKAT: // unlinkat(fd, path = a, flags = b)
    status = unlinkAt(fd, a, b);
    break;

  case AtOp::RENAMEAT: // renameat(fd, from = a, tofd = c, to = b)
    status = renameAt(fd, a, c, b);
    break;

  case AtOp::SYMLINKAT: // symlinkat(target = a, fd, linkpath = b)
    status = symlinkAt(a, fd, b);
    break;

  case AtOp::READLINKAT: // readlinkat(fd, path = a, buffer = b, size = c)
    status = readLinkAt(fd, a, b, c);
    break;

  case AtOp::LINKAT: // linkat(fd, path = a, tofd = c, to = b, flags = d)
    status = linkAt(fd, a, c, b, d);
    break;

  case AtOp::FCHMODAT: // fchmodat(fd, path = a, mode = c, flags = b)
    status = changeMode(fd, a, b, c);
    break;

  case AtOp::FCHOWNAT: // fchownat(fd, path = a, uid = b, gid = c, flags = d)
    status = changeOwner(fd, a, b, c, d);
    break;

  case AtOp::UTIMENSAT: // utimensat(fd, path = a, times = b and c, flags = d)
    status = setTimes(fd, a, b, c, d);
    break;

  case AtOp::FACCESSAT: // faccessat(fd, path = a, mode = b, flags = c)
    status = checkAccess(fd, a, b, c);
    break;

  case AtOp::FCNTL: // fcntl(fd, command = b, argument = c)
    status = control(fd, b, c);
    break;

  case AtOp::FLOCK: // flock(fd, operation = b)
    status = lockFile(fd, b);
    break;

  case AtOp::FSYNC: // fsync(fd), fdatasync(fd) or F_FULLFSYNC, by b
    status = syncFile(fd, b);
    break;

  case AtOp::STATFS: // fstatfs(fd) or, with fd -1, statfs(path = a); buf = c
    status = statFileSystem(fd, a, c);
    break;

  case AtOp::FCHDIR: // fchdir(fd)
    status = changeDirectory(fd);
    break;

  case AtOp::UMASK: // umask(mask = c)
    status = setUmask(c);
    break;

  default:
    return darwin::INVALID_ARGUMENT;
  }

  if (!status)
    machine.mem().mustStore(block + 40, &result, 8);

  return status;
}

// A directory descriptor does not matter for an absolute path.
bool FileAt::directory(int64_t fd, uint64_t path, int &out) {
  Memory &m = machine.mem();
  uint8_t c = 0;

  if (path && m.read(path, &c, 1) && c == '/') {
    out = AT_FDCWD;
    return true;
  }

  return descriptors.hostDirectory(fd, out);
}

int64_t FileAt::check(bool ok) { return ok ? 0 : fileError(errno); }

// openat(fd, path, flags, mode), see DescriptorCalls::openHost.
int64_t FileAt::openAt(int64_t fd, uint64_t path, uint64_t flags,
                       uint64_t mode) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  // a negative result is -errno of the host
  const int opened = files.openHost(dirfd, m.path(path).c_str(), flags, mode);

  if (opened < 0)
    return fileError(-opened);

  result = opened;
  return 0;
}

int64_t FileAt::makeDirectory(int64_t fd, uint64_t path, uint64_t mode) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  return check(mkdirat(dirfd, m.path(path).c_str(), (mode_t)(mode & 07777)) ==
               0);
}

int64_t FileAt::unlinkAt(int64_t fd, uint64_t path, int64_t flags) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)darwin::REMOVE_DIR)
    return fileError(EINVAL);

  const bool ok =
      unlinkat(dirfd, m.path(path).c_str(), hostAtFlags((int)flags)) == 0;

  if (!ok && errno == EISDIR && !(flags & darwin::REMOVE_DIR))
    errno = EPERM; // Darwin refuses to unlink a directory with EPERM

  return check(ok);
}

int64_t FileAt::renameAt(int64_t fd, uint64_t fromPath, int64_t toFd,
                         uint64_t toPath) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;
  int dirfd2 = AT_FDCWD;

  if (!directory(fd, fromPath, dirfd) || !directory(toFd, toPath, dirfd2))
    return darwin::BAD_DESCRIPTOR;

  // The strings are copied because the call runs without the lock.
  std::string from = m.path(fromPath), to = m.path(toPath);

  return check(unlocked(machine, [&] {
                 return renameat(dirfd, from.c_str(), dirfd2, to.c_str());
               }) == 0);
}

int64_t FileAt::symlinkAt(uint64_t target, int64_t fd, uint64_t linkPath) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, linkPath, dirfd))
    return darwin::BAD_DESCRIPTOR;

  return check(symlinkat(m.cstring(target).c_str(), dirfd,
                         m.path(linkPath).c_str()) == 0);
}

// readlinkat(fd, path, buffer, size). The result has no NUL.
int64_t FileAt::readLinkAt(int64_t fd, uint64_t path, uint64_t buffer,
                           int64_t size) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (size < 0 || size > (1 << 20))
    return darwin::INVALID_ARGUMENT;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (isSystemVersionPath(m.path(path).c_str())) // no link
    return fileError(EINVAL);

  std::vector<char> out((size_t)size + 1);
  // Darwin accepts a buffer of size 0 and returns 0; Linux fails with EINVAL.
  ssize_t n = readlinkat(dirfd, m.path(path).c_str(), out.data(),
                         size ? (size_t)size : 1);

  if (n > 0 && !size)
    n = 0;

  if (n < 0)
    return fileError(errno);

  if (n)
    m.mustStore(buffer, out.data(), (size_t)n);

  result = n;
  return 0;
}

int64_t FileAt::linkAt(int64_t fd, uint64_t path, int64_t toFd, uint64_t toPath,
                       int64_t flags) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;
  int dirfd2 = AT_FDCWD;

  if (!directory(fd, path, dirfd) || !directory(toFd, toPath, dirfd2))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)darwin::SYMLINK_FOLLOW)
    return fileError(EINVAL);

  return check(linkat(dirfd, m.path(path).c_str(), dirfd2,
                      m.path(toPath).c_str(), hostAtFlags((int)flags)) == 0);
}

int64_t FileAt::changeMode(int64_t fd, uint64_t path, int64_t flags,
                           int64_t mode) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  // Without a path this is fchmod(fd, mode).
  if (!path) {
    if (descriptors.belongsToLoader((int)fd))
      return darwin::BAD_DESCRIPTOR;

    return check(fchmod((int)fd, (mode_t)(mode & 07777)) == 0);
  }

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)darwin::SYMLINK_NO_FOLLOW)
    return fileError(EINVAL);

  return check(fchmodat(dirfd, m.path(path).c_str(), (mode_t)(mode & 07777),
                        hostAtFlags((int)flags)) == 0);
}

int64_t FileAt::changeOwner(int64_t fd, uint64_t path, int64_t uid, int64_t gid,
                            int64_t flags) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  // Without a path this is fchown(fd, uid, gid).
  if (!path) {
    if (descriptors.belongsToLoader((int)fd))
      return darwin::BAD_DESCRIPTOR;

    return check(fchown((int)fd, (uid_t)uid, (gid_t)gid) == 0);
  }

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)darwin::SYMLINK_NO_FOLLOW)
    return fileError(EINVAL);

  return check(fchownat(dirfd, m.path(path).c_str(), (uid_t)uid, (gid_t)gid,
                        hostAtFlags((int)flags)) == 0);
}

int64_t FileAt::setTimes(int64_t fd, uint64_t path, int64_t accessed,
                         int64_t modified, int64_t flags) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  // The access and modification time in ns, -1 now, -2 unchanged.
  struct timespec ts[2];
  int64_t v[2] = {accessed, modified};

  for (int i = 0; i < 2; i++) {
    if (v[i] == -1) {
      ts[i].tv_sec = 0;
      ts[i].tv_nsec = UTIME_NOW;
    } else if (v[i] == -2) {
      ts[i].tv_sec = 0;
      ts[i].tv_nsec = UTIME_OMIT;
    } else {
      ts[i].tv_sec = v[i] / 1000000000;
      ts[i].tv_nsec = v[i] % 1000000000;

      if (ts[i].tv_nsec < 0) {
        ts[i].tv_sec--;
        ts[i].tv_nsec += 1000000000;
      }
    }
  }

  // Without a path this is futimens(fd, times).
  if (!path) {
    if (descriptors.belongsToLoader((int)fd))
      return darwin::BAD_DESCRIPTOR;

    return check(futimens((int)fd, ts) == 0);
  }

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)darwin::SYMLINK_NO_FOLLOW)
    return fileError(EINVAL);

  return check(
      utimensat(dirfd, m.path(path).c_str(), ts, hostAtFlags((int)flags)) == 0);
}

int64_t FileAt::checkAccess(int64_t fd, uint64_t path, int64_t mode,
                            int64_t flags) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  if (flags & ~(int64_t)(darwin::EACCESS | darwin::SYMLINK_NO_FOLLOW))
    return fileError(EINVAL);

  // Darwin ignores mode bits other than R_OK, W_OK and X_OK.
  std::string name = mode & W_OK ? m.path(path) : hostPathToRead(m.path(path));

  bool slash = false;

  if (isClosedFdPath(name.c_str()))
    return fileError(EBADF);

  if (isSystemVersionPath(name.c_str(), &slash)) {
    const int error = slash ? ENOTDIR : accessSystemVersion((int)(mode & 7));
    return error ? fileError(error) : 0;
  }

  return check(faccessat(dirfd, name.c_str(), (int)(mode & 7),
                         hostAtFlags((int)flags)) == 0);
}

// mkfifoat of the host.
static int hostMkfifoAt(int dirfd, const char *path, mode_t mode) {
#ifdef __APPLE__
  // macOS has it from 13.0 on.
  if (__builtin_available(macOS 13.0, *))
    return mkfifoat(dirfd, path, mode);

  if (dirfd == AT_FDCWD || path[0] == '/')
    return mkfifo(path, mode);

  std::string directory;
  struct stat st;
  int error = fstat(dirfd, &st) ? errno : !S_ISDIR(st.st_mode) ? ENOTDIR : 0;

  if (!error)
    error = *path ? hostDescriptorPath(dirfd, directory) : ENOENT;

  if (error) {
    errno = error;
    return -1;
  }

  // The FIFO is made by name: a directory that is renamed in between does not
  // get it.
  return mkfifo(joinPath(directory, path).c_str(), mode);
#else
  return mkfifoat(dirfd, path, mode);
#endif
}

int64_t FileAt::makeFifo(int64_t fd, uint64_t path, uint64_t mode) {
  Memory &m = machine.mem();
  int dirfd = AT_FDCWD;

  if (!directory(fd, path, dirfd))
    return darwin::BAD_DESCRIPTOR;

  return check(
      hostMkfifoAt(dirfd, m.path(path).c_str(), (mode_t)(mode & 07777)) == 0);
}

int64_t FileAt::changeDirectory(int64_t fd) {
  int descriptor = (int)fd;

  if (!descriptors.mayBeUsed(descriptor))
    return darwin::BAD_DESCRIPTOR;

  return check(fchdir(descriptor) == 0);
}

int64_t FileAt::setUmask(uint64_t mask) {
  result = umask((mode_t)(mask & 0777));
  return 0;
}

int64_t FileAt::control(int64_t fd, int64_t command, int64_t argument) {
  FcntlCall call(machine, descriptors, (int)fd, (int)command, argument);
  const int64_t status = call.run();
  result = call.result();
  return status;
}
