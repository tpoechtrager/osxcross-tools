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

// open(2) of the program.

#include "core/machine.h"
#include "syscalls/host.h"
#include "syscalls/system-version.h"
#include "support/fds.h"
#include "support/path.h"
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

int Syscalls::openHost(int dirfd, const char *path, uint64_t flags,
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
    beforeWait();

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
    auto openIt = [&] {
      return openat(dirfd, path, hf | O_CLOEXEC, (mode_t)(mode & 07777));
    };
    struct stat st;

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
      if (!privateMaps.empty() && fstatat(dirfd, path, &st, 0) == 0) {
        beforeWriting(st);

        if (hf & O_TRUNC)
          beforeCut(st, 0);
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
  }

  if (locks) {
    int op = (flags & darwin::EXCLUSIVE_LOCK) ? LOCK_EX : LOCK_SH;

    if (flags & darwin::NON_BLOCK)
      op |= LOCK_NB;

    // A signal can end the wait for the lock. With O_EXCL, a restarted call
    // would fail because the file exists.
    int rc;
    willNotBlock = op & LOCK_NB;

    if (int64_t g = machine.blockingCall(!(hf & O_EXCL), rc,
                                         [&] { return flock(fd, op); })) {
      close(fd);
      return (int)g;
    }

    if (rc < 0) {
      int e = errno;
      close(fd);
      return -e;
    }
  }

  descriptors.add(fd, flags & darwin::CLOSE_ON_EXEC);

  return fd;
}
