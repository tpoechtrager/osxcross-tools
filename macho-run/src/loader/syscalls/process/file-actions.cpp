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
#include "syscalls/files/host-stat.h"
#include "syscalls/process/process-calls.h"
#include "syscalls/process/start-process.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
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

ExecActions::ExecActions(Machine &machine, Descriptors &descriptors,
                         DescriptorCalls &files)
    : machine(machine), descriptors(descriptors), files(files) {
  rlimit rl;
  limit = getrlimit(RLIMIT_NOFILE, &rl) ? 0 : rl.rlim_cur;
  // not a number of the loader while another thread has raised the limit
  limit = std::min<uint64_t>(limit, (uint64_t)fdBase());
}

ExecActions::~ExecActions() {
  for (int fd : owned)
    close(fd);
}

bool ExecActions::mayBeUsed(int fd) const {
  auto found = slots.find(fd);

  if (found != slots.end())
    return found->second.source >= 0;

  // the program may have closed a standard descriptor
  return fd >= 0 && fd <= 2 ? descriptors.isOpen(fd)
                            : descriptors.mayBeUsed(fd);
}

ExecActions::Slot &ExecActions::slot(int fd) {
  auto found = slots.find(fd);

  if (found != slots.end())
    return found->second;

  const bool open = descriptors.mayBeUsed(fd) && fcntl(fd, F_GETFD) >= 0;
  return slots.insert({fd, {open ? fd : -1, descriptors.closesOnExec(fd)}})
      .first->second;
}

int ExecActions::own(int fd) {
  // not below fdBase(), where the numbers of the program are
  const int copy = fcntl(fd, F_DUPFD_CLOEXEC, fdBase());

  if (copy < 0)
    throw std::system_error(errno == EINVAL ? EMFILE : errno,
                            std::generic_category());

  owned.push_back(copy);
  return copy;
}

int ExecActions::take(int fd, bool wait) {
  const int source = slot(fd).source;

  // A number that keeps what it has needs no copy. One is taken if the number
  // gets something else, or if another thread may change it during a later
  // open. Closing a copy drops the fcntl locks on the file, which a call that
  // fails must not do: commit() copies a locked descriptor.
  if (source != fd || !(replaced.count(fd) || wait) || holdsRecordLock(fd))
    return source;

  return own(fd);
}

std::string ExecActions::viewPath(const std::string &path) {
  int number = -1;
  char end;

  // A path of a descriptor means the one of the view.
  if (path == "/dev/stdin" || path == "/dev/stdout" || path == "/dev/stderr")
    number = path == "/dev/stdin" ? 0 : path == "/dev/stdout" ? 1 : 2;
  else if (sscanf(path.c_str(), "/dev/fd/%d%c", &number, &end) != 1)
    number = -1;

  if (number >= 0) {
    if (!mayBeUsed(number) || slot(number).source < 0)
      throw std::system_error(EBADF, std::generic_category());

    return "/dev/fd/" + std::to_string(slot(number).source);
  }

  return path;
}

int ExecActions::openFile(const SpawnAction &a) {
  const std::string path = viewPath(a.path);
  int error = 0;
  // The open of a FIFO waits, maybe for another thread of the program.
  const int fd = unlocked(
      machine,
      [&] {
        const int low = openat(cwd < 0 ? AT_FDCWD : cwd, path.c_str(),
                               a.arg | O_CLOEXEC, (mode_t)a.mode);

        if (low < 0) {
          error = errno;
          return -1;
        }

        const int high = fcntl(low, F_DUPFD_CLOEXEC, fdBase());
        error = high < 0 ? EMFILE : 0;
        close(low);
        return high;
      },
      false);

  if (fd < 0)
    throw std::system_error(error, std::generic_category());

  owned.push_back(fd);
  return fd;
}

// The flags of a descriptor that only names a directory.
#if defined(O_PATH)
static const int DirectoryOnly = O_PATH | O_DIRECTORY;
#elif defined(O_SEARCH)
static const int DirectoryOnly = O_SEARCH | O_DIRECTORY;
#else
static const int DirectoryOnly = O_RDONLY | O_DIRECTORY;
#endif

// chdir(path) in the view, where 'dir' is what a relative path starts at.
void ExecActions::changeDirectory(int dir, const char *path) {
  const int fd = openat(dir, path, DirectoryOnly | O_CLOEXEC);

  if (fd < 0)
    throw std::system_error(errno, std::generic_category());

  // the permission to search it, which chdir asks for
  const int denied = faccessat(fd, ".", X_OK, AT_EACCESS) ? errno : 0;
  const int copy = fcntl(fd, F_DUPFD_CLOEXEC, fdBase());
  close(fd);

  if (copy >= 0)
    owned.push_back(copy);

  if (denied || copy < 0)
    throw std::system_error(denied ? denied : EMFILE, std::generic_category());

  cwd = copy;
}

std::string ExecActions::directory() const {
  std::string path;

  if (cwd >= 0)
    if (int e = hostDescriptorPath(cwd, path))
      throw std::system_error(e, std::generic_category());

  return path;
}

void ExecActions::run(const std::vector<SpawnAction> &actions) {
  auto fail = [](int e) {
    throw std::system_error(e, std::generic_category());
  };
  size_t waits = 0; // the number of actions up to the last open that may wait

  // Up to three for each action, and one of commit(): push_back() must not
  // throw with a descriptor in hand.
  owned.reserve(3 * actions.size() + 1);

  for (size_t i = 0; i < actions.size(); i++) {
    const SpawnAction &a = actions[i];

    if (a.kind == ActionKind::OPEN || a.kind == ActionKind::CLOSE)
      replaced.insert(a.fd);
    else if (a.kind == ActionKind::DUP2 && a.fd != a.arg)
      replaced.insert(a.arg);

    if (a.kind == ActionKind::OPEN && !(a.arg & O_NONBLOCK))
      waits = i + 1;
  }

  raised.reset(new LoaderFdLimit);

  for (size_t i = 0; i < actions.size(); i++) {
    const SpawnAction &a = actions[i];

    switch (a.kind) {
    case ActionKind::DUP2: {
      if (!mayBeUsed(a.fd) || a.arg < 0 || (uint64_t)a.arg >= limit ||
          slot(a.fd).source < 0) {
        fail(EBADF);
      }

      // dup2 onto itself only clears FD_CLOEXEC
      int source = slot(a.fd).source;

      if (a.fd != a.arg)
        source = take(a.fd, i + 1 < waits);

      Slot &to = slot(a.arg);
      to.source = source;
      to.closeOnExec = false;
      named.insert(a.arg);
      break;
    }

    case ActionKind::OPEN: {
      const int opened = openFile(a);

      if (a.fd < 0 || (uint64_t)a.fd >= limit)
        fail(EBADF);

      Slot &to = slot(a.fd);
      to.source = opened;
      to.closeOnExec = false;
      named.insert(a.fd);
      break;
    }

    case ActionKind::CLOSE:
      if (mayBeUsed(a.fd)) {
        Slot &s = slot(a.fd);
        s.source = -1;
        s.closed = true;
      } else if (!named.count(a.fd)) {
        fail(EBADF);
      }

      named.erase(a.fd);
      break;

    case ActionKind::INHERIT:
      if (!mayBeUsed(a.fd))
        fail(EBADF);

      slot(a.fd).closeOnExec = false;
      named.insert(a.fd);
      break;

    case ActionKind::CHDIR:
      changeDirectory(cwd < 0 ? AT_FDCWD : cwd, viewPath(a.path).c_str());
      break;

    case ActionKind::FCHDIR:
      if (!mayBeUsed(a.fd) || slot(a.fd).source < 0)
        fail(EBADF);

      changeDirectory(slot(a.fd).source, ".");
      break;
    }
  }
}

// The directory first: the permission to search it may be gone since the
// action, and nothing else has changed then. Returns the way back for a later
// failure, or -1.
int ExecActions::enterDirectory() {
  int back = -1;

  if (cwd < 0)
    return back;

  const int here = open(".", DirectoryOnly | O_CLOEXEC);

  if (here >= 0) {
    back = fcntl(here, F_DUPFD_CLOEXEC, fdBase());
    close(here);

    if (back >= 0)
      owned.push_back(back);
  }

  if (fchdir(cwd) != 0)
    throw std::system_error(errno, std::generic_category());

  return back;
}

// Nothing else has changed when one of these fails. setsid() fails for the
// leader of a group, which SETPGROUP can make of the caller.
static void setGroupAndSession(const SpawnAttr &attr) {
  auto fail = [](int e) {
    throw std::system_error(e, std::generic_category());
  };
  const bool group = attr.flags & SPAWN_SET_PGROUP;

  if ((attr.flags & SPAWN_SET_SID) &&
      (group ? !attr.pgroup || attr.pgroup == getpid()
             : getpgrp() == getpid())) {
    fail(EPERM);
  }

  if (group && setpgid(0, attr.pgroup) != 0)
    fail(errno);

  if ((attr.flags & SPAWN_SET_SID) && setsid() < 0)
    fail(errno);
}

void ExecActions::applyDescriptors(uint32_t flags) {
  // The copies that take() has left to here: of locked descriptors whose own
  // number changes below.
  for (auto &s : slots) {
    Slot &to = s.second;
    const auto from = slots.find(to.source);

    if (to.source >= 0 && to.source != s.first && from != slots.end() &&
        (from->second.closed || from->second.source != to.source)) {
      to.source = own(to.source);
    }
  }

  // As with close(), everything noted for the descriptor goes. One that was
  // not open gives an error, which does not matter here.
  for (auto &s : slots)
    if (s.second.closed)
      files.close(s.first);

  for (auto &s : slots) {
    const int fd = s.first, source = s.second.source;

    if (source < 0)
      continue;

    if (source != fd) {
      if (dup2(source, fd) < 0)
        throw std::system_error(errno, std::generic_category());

      descriptors.addAboveStandard(fd);
    }

    // A number that no action has named keeps its flag: another thread may
    // have put another file there.
    if (named.count(fd))
      descriptors.setCloseOnExec(fd, s.second.closeOnExec);
  }

  if (flags & SPAWN_CLOEXEC_DEFAULT) {
    for (int fd = 0; fd <= 2; fd++)
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);

    for (int fd : descriptors.opened())
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);
  }
}

void ExecActions::commit(const SpawnAttr &attr) {
  if (committed)
    return;

  const int back = enterDirectory();

  try {
    setGroupAndSession(attr);
    committed = true;
    applyDescriptors(attr.flags);
  } catch (...) {
    if (back >= 0 && fchdir(back) != 0) {
      // the caller stays in the new directory
    }

    throw;
  }

  // the program that follows gets the limit of the caller
  raised.reset();
}
