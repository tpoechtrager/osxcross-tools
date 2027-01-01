/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// open() of the program, with the lock of O_SHLOCK and O_EXLOCK and the O_TRUNC
// that waits for it (descriptor-calls.h).

#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptor-calls.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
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

namespace {
// The descriptor that lockOpened works on: closed and its number given up,
// unless the call succeeds.
struct Opened {
  Descriptors &descriptors;
  int fd;
  bool keep = false;

  ~Opened() {
    descriptors.release(fd);

    if (!keep)
      ::close(fd);
  }
};
} // namespace

int DescriptorCalls::lockOpened(int fd, int hf, uint64_t flags, bool cut) {
  Opened opened{descriptors, fd};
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

    if (g)
      return (int)g;
  }

  if (error)
    return -error;

  opened.keep = true;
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
