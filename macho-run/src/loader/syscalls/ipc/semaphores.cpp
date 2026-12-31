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

// POSIX named semaphores (sem_open and the rest): Call::SEM_OPEN and Call::SEM.
//
// A guest semaphore is a named semaphore of the host, so that other guest
// processes (and their loaders) share it. The host name is "/macho-run-sem."
// and the Darwin name in hex (a macOS host: a hash of it): Darwin's names are
// plain strings ("a", "/a" and "/a/b" are three different semaphores) that host
// names cannot hold. The runtime gets a number that indexes `sems`.
//
// The loader waits in slices, so that the program can still end (--timeout);
// the runtime then calls again (-SEM_RETRY, the value of -MRUN_NET_RETRY). A
// signal of the guest ends a wait with EINTR.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "syscalls/blocking.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <cstdio>
#include <cstdlib>
#include <semaphore.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
enum SemOp { CLOSE = 0, POST = 1, TRY_WAIT = 2, WAIT = 3, UNLINK = 4 };
enum { SEM_RETRY = 0x4000, NAME_LIMIT = 30, VALUE_MAX = 32767 };
// <errno.h> of Darwin.

int semError(int e) {
  switch (e) {
  case ENOENT:
    return darwin::NO_ENTRY;
  case EEXIST:
    return darwin::FILE_EXISTS;
  case EACCES:
  case EPERM:
    return darwin::PERMISSION_DENIED;
  case EMFILE:
  case ENFILE:
    return darwin::TOO_MANY_OPEN_FILES;
  case EAGAIN:
    return darwin::WOULD_BLOCK;
  case ENAMETOOLONG:
    return darwin::NAME_TOO_LONG;
  default:
    return darwin::INVALID_ARGUMENT;
  }
}

std::string hostName(const std::string &name) {
#ifdef __APPLE__
  // A name of the host has at most 31 characters: a hash (FNV-1a) of the
  // guest's name stands for it.
  uint64_t hash = 0xcbf29ce484222325ull;

  for (unsigned char c : name)
    hash = (hash ^ c) * 0x100000001b3ull;

  char host[32];
  snprintf(host, sizeof host, "/macho-run.%016llx", (unsigned long long)hash);
  return host;
#else
  static const char Hex[] = "0123456789abcdef";
  std::string h = "/macho-run-sem.";

  for (unsigned char c : name) {
    h += Hex[c >> 4];
    h += Hex[c & 15];
  }

  return h;
#endif
}

// glibc keeps named semaphores as files in /dev/shm. A chroot or a container
// may not have it (sem_open then fails with ENOENT). The loader puts the same
// files into this directory instead. Empty: the host has named semaphores.
const std::string &fallbackDir() {
#ifdef __linux__
  static const std::string FallbackDirectory = [] {
    const char *tmp = getenv("TMPDIR");

    if (access("/dev/shm", W_OK | X_OK) == 0) {
      return std::string();
    }

    // /tmp first: processes with another TMPDIR share the semaphores too.
    return std::string(
        access("/tmp", W_OK | X_OK) != 0 && tmp && *tmp ? tmp : "/tmp");
  }();
#else
  static const std::string FallbackDirectory;
#endif
  return FallbackDirectory;
}

#ifdef __linux__
// Creates FILE with a semaphore in it. The file gets its name when it is
// complete. False: errno.
bool createSem(const std::string &file, mode_t mode, unsigned value) {
  // Not mkstemp: open applies the umask to MODE. Reading the umask means
  // changing it, and other threads create files meanwhile.
  static std::atomic<unsigned> number;
  std::string temp;
  int fd;

  do {
    temp =
        file + "." + std::to_string(getpid()) + "." + std::to_string(number++);
    fd = open(temp.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, mode);
  } while (fd < 0 && errno == EEXIST);

  sem_t s;

  if (fd < 0)
    return false;

  bool ok = sem_init(&s, 1, value) == 0 &&
            write(fd, &s, sizeof s) == (ssize_t)sizeof s &&
            link(temp.c_str(), file.c_str()) == 0;
  int e = errno;
  close(fd);
  unlink(temp.c_str());
  errno = e;
  return ok;
}
#endif

sem_t *openSem(const std::string &name, int flags, mode_t mode,
               unsigned value) {
#ifdef __linux__
  if (!fallbackDir().empty()) {
    const std::string file = fallbackDir() + name;

    for (;;) {
      if ((flags & O_CREAT) && !createSem(file, mode, value) &&
          (errno != EEXIST || (flags & O_EXCL))) {
        return SEM_FAILED;
      }

      int fd = open(file.c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);

      if (fd < 0) {
        if (errno == ENOENT && (flags & O_CREAT))
          continue; // unlinked meanwhile

        return SEM_FAILED;
      }

      struct stat st;
      void *p = MAP_FAILED;

      if (fstat(fd, &st) == 0 && st.st_size == (off_t)sizeof(sem_t)) {
        p = mmap(nullptr, sizeof(sem_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                 0);
      } else {
        errno = EINVAL;
      }

      int e = errno;
      close(fd);
      errno = e;
      return p == MAP_FAILED ? SEM_FAILED : (sem_t *)p;
    }
  }
#endif
  return sem_open(name.c_str(), flags, mode, value);
}

int closeSem(sem_t *s) {
  return fallbackDir().empty() ? sem_close(s) : munmap(s, sizeof *s);
}

int unlinkSem(const std::string &name) {
  return fallbackDir().empty() ? sem_unlink(name.c_str())
                               : unlink((fallbackDir() + name).c_str());
}

// sem_timedwait of S until END (CLOCK_REALTIME). macOS has none: it polls, with
// growing pauses. A signal ends the pause, so the call fails with EINTR as
// sem_timedwait does.
int timedWait(sem_t *s, const timespec &end) {
#ifdef __APPLE__
  for (long pause = 20000;; pause = std::min(2 * pause, 1000000L)) {
    if (sem_trywait(s) == 0)
      return 0;

    if (errno != EAGAIN)
      return -1;

    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);

    if (now.tv_sec > end.tv_sec ||
        (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec)) {
      errno = ETIMEDOUT;
      return -1;
    }

    const timespec d = {0, pause};

    if (nanosleep(&d, nullptr) != 0)
      return -1;
  }
#else
  return sem_timedwait(s, &end);
#endif
}

// The guest's name, or false when it is too long (ENAMETOOLONG) or unreadable.
bool guestName(Memory &m, uint64_t addr, std::string &name, int &error) {
  name.clear();

  for (size_t i = 0; i <= NAME_LIMIT; i++) {
    char c;

    if (!m.read(addr + i, &c, 1)) {
      error = darwin::BAD_ADDRESS;
      return false;
    }

    if (!c)
      return true;

    name += c;
  }

  error = darwin::NAME_TOO_LONG;
  return false;
}
} // namespace

// sem_open(name, oflag, mode, value): the number of the semaphore, or -errno.
void Syscalls::sysSemOpen(uint64_t nameAddr, uint64_t oflag, uint64_t mode,
                          uint64_t value) {
  std::string name;
  int error = 0;

  if (!guestName(machine.mem(), nameAddr, name, error)) {
    machine.setRet(-error);
    return;
  }

  int flags = (oflag & darwin::CREATE ? O_CREAT : 0) |
              (oflag & darwin::EXCLUSIVE ? O_EXCL : 0);

  if ((flags & O_CREAT) && (uint32_t)value > VALUE_MAX) {
    machine.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  sem_t *s =
      openSem(hostName(name), flags, (mode_t)(mode & 07777), (unsigned)value);

  if (s == SEM_FAILED) {
    machine.setRet(-semError(errno));
    return;
  }

  size_t i = 0;

  while (i < sems.size() && sems[i])
    i++;

  if (i == sems.size())
    sems.push_back(nullptr);

  sems[i] = s;
  machine.setRet(i);
}

// The other calls: OP on the semaphore number ARG (sem_unlink: ARG is the
// name).
void Syscalls::sysSem(uint64_t op, uint64_t arg) {
  if (op == UNLINK) {
    std::string name;
    int error = 0;

    if (!guestName(machine.mem(), arg, name, error))
      machine.setRet(-error);
    else
      machine.setRet(unlinkSem(hostName(name)) == 0 ? 0 : -semError(errno));

    return;
  }

  if (arg >= sems.size() || !sems[arg]) {
    machine.setRet(-darwin::BAD_DESCRIPTOR);
    return;
  }

  sem_t *s = (sem_t *)sems[arg];
  int r;

  switch (op) {
  case CLOSE:
    closeSem(s);
    sems[arg] = nullptr;
    machine.setRet(0);
    return;

  case POST:
    machine.setRet(sem_post(s) == 0 ? 0 : -semError(errno));
    return;

  case TRY_WAIT:
    machine.setRet(sem_trywait(s) == 0 ? 0 : -semError(errno));
    return;

  case WAIT:
    while ((r = sem_trywait(s)) != 0 && errno == EINTR) {
    }

    if (r == 0) {
      machine.setRet(0);
      return;
    }

    beforeWait();

    {
      timespec t;
      clock_gettime(CLOCK_REALTIME, &t);
      t.tv_nsec += 100000000;

      if (t.tv_nsec >= 1000000000) {
        t.tv_sec++;
        t.tv_nsec -= 1000000000;
      }

      // Darwin's sem_wait fails with EINTR after a handler, also one with
      // SA_RESTART.
      if (int64_t g = blockingCall(machine, false, r,
                                   [&] { return timedWait(s, t); })) {
        machine.setRet(g);
        return;
      }

      if (r == 0)
        machine.setRet(0);
      else
        machine.setRet(-SEM_RETRY);
    }

    return;

  default:
    machine.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }
}
