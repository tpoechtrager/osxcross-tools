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

// The file actions of posix_spawn: those of a new process, and those that
// POSIX_SPAWN_SETEXEC applies to this one.
#include "core/call-workers.h"
#include "core/machine.h"
#include "support/own-descriptors.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptor-calls.h"
#include "syscalls/process/process-calls.h"
#include "syscalls/process/start-process.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

// Whether this process holds an fcntl lock on the file of 'fd'.
static bool holdsRecordLock(int fd) {
  FILE *f = fopen(("/proc/self/fdinfo/" + std::to_string(fd)).c_str(), "re");

  if (!f)
    return false;

  char line[256];
  bool locked = false;

  while (!locked && fgets(line, sizeof line, f))
    locked = strncmp(line, "lock:", 5) == 0 && strstr(line, "POSIX");

  fclose(f);
  return locked;
}

// Clears close-on-exec of 'fd' in the child only.
static void inherit(posix_spawn_file_actions_t &fa, int fd) {
#ifdef __APPLE__
  posix_spawn_file_actions_addinherit_np(&fa, fd);
#else
  posix_spawn_file_actions_adddup2(&fa, fd, fd);
#endif
}

bool ProcessStart::opensFifo() const {
  bool waits = false;

  if (actions && (machine.cpu().realThreads() || CallWorkers::onWorker())) {
    for (auto &a : *actions) {
      struct stat st;

      waits |= a.kind == ActionKind::OPEN && !(a.arg & O_NONBLOCK) &&
               stat(inChild(a.path).c_str(), &st) == 0 && S_ISFIFO(st.st_mode);
    }
  }

  return waits;
}

void ProcessStart::copyDescriptors(posix_spawn_file_actions_t &fa,
                                   uint32_t flags, Copies &copies) const {
  std::set<int> all = descriptors.opened();
  all.insert({0, 1, 2});

  for (int fd : all) {
    // closing a copy would drop the lock: the child gets the descriptor
    // itself
    if (holdsRecordLock(fd)) {
      if (fd > 2 && !descriptors.closesOnExec(fd) &&
          !(flags & SPAWN_CLOEXEC_DEFAULT))
        posix_spawn_file_actions_adddup2(&fa, fd, fd);

      continue;
    }

    int copy = fcntl(fd, F_DUPFD_CLOEXEC, fdBase());

    if (copy < 0 && errno != EBADF)
      throw std::system_error(errno, std::generic_category());

    if (copy >= 0) {
      copies.fds.emplace_back(fd, copy);
      posix_spawn_file_actions_adddup2(&fa, copy, fd);
    }
  }
}

void ProcessStart::inheritDescriptors(posix_spawn_file_actions_t &fa) const {
  for (int fd : descriptors.opened())
    if (fd > 2 && !descriptors.closesOnExec(fd))
      inherit(fa, fd);
}

void ProcessStart::addActions(posix_spawn_file_actions_t &fa,
                              std::set<int> &named) const {
  if (actions) {
    for (auto &a : *actions) {
      switch (a.kind) {
      case ActionKind::DUP2:
        posix_spawn_file_actions_adddup2(&fa, a.fd, a.arg);
        named.insert(a.arg);
        break;

      case ActionKind::OPEN:
        posix_spawn_file_actions_addopen(&fa, a.fd, a.path.c_str(), a.arg,
                                         (mode_t)a.mode);
        named.insert(a.fd);
        break;

      case ActionKind::CLOSE:
        // Darwin fails with EBADF for a descriptor that is not open; glibc
        // ignores it.
        if (!(a.fd >= 0 && (descriptors.mayBeUsed(a.fd) || named.count(a.fd))))
          throw std::system_error(EBADF, std::generic_category());

        posix_spawn_file_actions_addclose(&fa, a.fd);
        named.erase(a.fd);
        break;

      case ActionKind::INHERIT:
        inherit(fa, a.fd);
        named.insert(a.fd);
        break;

      case ActionKind::CHDIR:
#if (defined(__APPLE__) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000) ||       \
    defined(__OpenBSD__)
        // macOS 26 deprecates the _np name, OpenBSD has none
        posix_spawn_file_actions_addchdir(&fa, a.path.c_str());
#else
        posix_spawn_file_actions_addchdir_np(&fa, a.path.c_str());
#endif
        break;

      case ActionKind::FCHDIR:
#if (defined(__APPLE__) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000) ||       \
    defined(__OpenBSD__)
        // macOS 26 deprecates the _np name, OpenBSD has none
        posix_spawn_file_actions_addfchdir(&fa, a.fd);
#else
        posix_spawn_file_actions_addfchdir_np(&fa, a.fd);
#endif
        break;
      }
    }
  }
}

void ProcessStart::closeDescriptors(posix_spawn_file_actions_t &fa,
                                    bool closeDefault, bool waits,
                                    const Copies &copies,
                                    const std::set<int> &named) const {
  // Standard descriptors never have close-on-exec on the host. One that took
  // the number of a closed one was made with it.
  for (int fd = 0; fd <= 2 && !waits; fd++)
    if ((closeDefault || descriptors.closesOnExec(fd)) && !named.count(fd))
      posix_spawn_file_actions_addclose(&fa, fd);
    else
      fcntl(fd, F_SETFD, 0);

  // The dup2 of a copy has cleared close-on-exec: close what the child must not
  // get.
  for (auto &fd : copies.fds)
    if ((closeDefault || descriptors.closesOnExec(fd.first)) &&
        !named.count(fd.first))
      posix_spawn_file_actions_addclose(&fa, fd.first);
}

// The file actions and attributes of posix_spawn with POSIX_SPAWN_SETEXEC,
// applied to this process before the exec.
void ProcessCalls::applyActions(const std::vector<SpawnAction> &actions,
                                const SpawnAttr *attr) {
  auto fail = [](int e) {
    throw std::system_error(e, std::generic_category());
  };
  auto own = [this](int fd) {
    descriptors.addAboveStandard(fd);
    descriptors.setCloseOnExec(fd, false);
  };
  auto guestFd = [this](int fd) { return descriptors.mayBeUsed(fd); };
  std::set<int> named;

  for (auto &a : actions) {
    switch (a.kind) {
    case ActionKind::DUP2:
      if (!guestFd(a.fd) || a.arg < 0)
        fail(EBADF);

      if (dup2(a.fd, a.arg) < 0)
        fail(errno);

      own(a.arg);
      named.insert(a.arg);
      break;

    case ActionKind::OPEN: {
      // The open of a FIFO waits, maybe for another thread of the program.
      int fd = unlocked(
          machine,
          [&] {
            return open(a.path.c_str(), a.arg | O_CLOEXEC, (mode_t)a.mode);
          },
          false);

      if (fd < 0)
        fail(errno);

      if (fd != a.fd) {
        int r = dup2(fd, a.fd);
        int e = errno;
        close(fd);

        if (r < 0)
          fail(e);
      }

      own(a.fd);
      named.insert(a.fd);
      break;
    }

    case ActionKind::CLOSE:
      if (guestFd(a.fd)) {
        // Everything noted for the descriptor goes, as with close(): the number
        // can be used again if the exec fails.
        files.close(a.fd);
      } else if (!named.count(a.fd)) {
        fail(EBADF);
      }

      named.erase(a.fd);
      break;

    case ActionKind::INHERIT:
      if (!guestFd(a.fd))
        fail(EBADF);

      descriptors.setCloseOnExec(a.fd, false);
      named.insert(a.fd);
      break;

    case ActionKind::CHDIR:
      if (chdir(a.path.c_str()) != 0)
        fail(errno);

      break;

    case ActionKind::FCHDIR:
      if (!guestFd(a.fd) || fchdir(a.fd) != 0)
        fail(guestFd(a.fd) ? errno : EBADF);

      break;
    }
  }

  if (attr->flags & SPAWN_CLOEXEC_DEFAULT) {
    for (int fd = 0; fd <= 2; fd++)
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);

    for (int fd : descriptors.opened())
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);
  }

  if ((attr->flags & SPAWN_SET_PGROUP) && setpgid(0, attr->pgroup) != 0)
    fail(errno);

  if ((attr->flags & SPAWN_SET_SID) && setsid() < 0)
    fail(errno);
}
