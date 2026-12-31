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

// Call::RENAME_FLAGS: renameatx_np. The block is {fromfd, from, tofd, to,
// flags}; a negative result is -errno of Darwin.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/blocking.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <string>
#ifdef __APPLE__
#include <sys/stdio.h>
#else
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace {
// The flags of Darwin (sys/stdio.h). RENAME_SECLUDE, NOFOLLOW_ANY and
// RESOLVE_BENEATH have no counterpart here.
constexpr uint64_t Secluded = 1, Swap = 2, Exclusive = 4, NoFollowAny = 0x10,
                   ResolveBeneath = 0x20;

#ifdef __linux__
// True when TO lies in the directory FROM, which no file system lets rename()
// move there.
bool movesIntoItself(int fromfd, const std::string &from, int tofd,
                     std::string to) {
  struct stat moved;

  if (fstatat(fromfd, from.c_str(), &moved, AT_SYMLINK_NOFOLLOW) ||
      !S_ISDIR(moved.st_mode))
    return false;

  while (to.size() > 1 && to.back() == '/')
    to.pop_back();

  const size_t slash = to.rfind('/');
  const std::string parent = slash == std::string::npos ? "."
                             : slash == 0               ? "/"
                                                        : to.substr(0, slash);
  int fd = openat(tofd, parent.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);

  while (fd >= 0) {
    struct stat at, above;

    if (fstat(fd, &at))
      break;

    if (at.st_dev == moved.st_dev && at.st_ino == moved.st_ino) {
      close(fd);
      return true;
    }

    const int up = openat(fd, "..", O_PATH | O_DIRECTORY | O_CLOEXEC);
    close(fd);
    fd = up;

    if (fd >= 0 && !fstat(fd, &above) && above.st_dev == at.st_dev &&
        above.st_ino == at.st_ino)
      break; // the root
  }

  if (fd >= 0)
    close(fd);

  return false;
}
#endif
} // namespace

void Syscalls::sysRenameFlags(uint64_t block) {
  Memory &m = machine.mem();
  int64_t a[5];

  if (!m.read(block, a, sizeof a)) {
    machine.setRet(-EFAULT);
    return;
  }

  const uint64_t flags = (uint32_t)a[4];

  if ((flags & ~(Secluded | Swap | Exclusive | NoFollowAny | ResolveBeneath)) ||
      (flags & (Swap | Exclusive)) == (Swap | Exclusive)) {
    machine.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  if (flags & (Secluded | NoFollowAny | ResolveBeneath)) {
    machine.setRet(-darwin::NOT_SUPPORTED);
    return;
  }

  std::string from = m.path(a[1]), to = m.path(a[3]);
  int dirfd = AT_FDCWD, dirfd2 = AT_FDCWD;

  // A directory descriptor does not matter for an absolute path.
  if ((from[0] != '/' && !descriptors.hostDirectory(a[0], dirfd)) ||
      (to[0] != '/' && !descriptors.hostDirectory(a[2], dirfd2))) {
    machine.setRet(-darwin::BAD_DESCRIPTOR);
    return;
  }

  int rc;
#ifdef __APPLE__
  rc = unlocked(machine, [&] {
    return renameatx_np(dirfd, from.c_str(), dirfd2, to.c_str(),
                        (unsigned)flags);
  });
#elif defined(__linux__)
  // RENAME_EXCHANGE, RENAME_NOREPLACE
  const unsigned hostFlags =
      (flags & Swap ? 2 : 0) | (flags & Exclusive ? 1 : 0);
  rc = unlocked(machine, [&] {
    return (int)syscall(SYS_renameat2, dirfd, from.c_str(), dirfd2, to.c_str(),
                        hostFlags);
  });

  // A file system without a flag says EINVAL (an old kernel ENOSYS), macOS
  // ENOTSUP.
  if (rc && hostFlags && (errno == EINVAL || errno == ENOSYS)) {
    if (errno == ENOSYS ||
        (!movesIntoItself(dirfd, from, dirfd2, to) &&
         !((flags & Swap) && movesIntoItself(dirfd2, to, dirfd, from)))) {
      machine.setRet(-darwin::NOT_SUPPORTED);
      return;
    }

    errno = EINVAL;
  }
#else
  if (flags) {
    machine.setRet(-darwin::NOT_SUPPORTED);
    return;
  }

  rc = unlocked(machine, [&] {
    return renameat(dirfd, from.c_str(), dirfd2, to.c_str());
  });
#endif
  machine.setRet(rc ? -fileError(errno) : 0);
}
