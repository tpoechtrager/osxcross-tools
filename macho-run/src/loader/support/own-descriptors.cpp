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

#include "support/own-descriptors.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <sys/resource.h>
#include <unistd.h>

// The descriptors and the descriptor limit of the loader, see
// own-descriptors.h.

static int lowestOwnFd = 1 << 14; // fdBase()
static std::mutex limitMutex;     // of the two below
static int raisedCount = 0;       // LoaderFdLimit objects that exist
static rlim_t programLimit = 0;   // the soft limit to put back

// The highest soft limit that the host accepts.
static rlim_t ceiling(const rlimit &rl) {
#ifdef __APPLE__ // kern.maxfilesperproc; RLIM_INFINITY is refused
  return std::min<rlim_t>(rl.rlim_max, 10240);
#else
  return rl.rlim_max;
#endif
}

// poll of macOS reports POLLNVAL at once for an open descriptor when the table
// of its waits ends below the number and the number is beyond the soft limit:
// the waits of the loader would not wait. The table grows with the first poll
// of a high descriptor below the limit and never shrinks. Darwin does not
// inherit it with fork.
void allowPoll() {
#ifdef __APPLE__
  LoaderFdLimit raised;
  rlimit rl;
  int p[2];

  if (getrlimit(RLIMIT_NOFILE, &rl) != 0 || pipe(p) != 0)
    return;

  pollfd high = {fcntl(p[0], F_DUPFD_CLOEXEC, (int)rl.rlim_cur - 1), POLLIN, 0};
  poll(&high, 1, 0);

  for (int fd : {p[0], p[1], high.fd})
    close(fd);
#endif
}

void initFds() {
  rlimit rl;

  if (getrlimit(RLIMIT_NOFILE, &rl) != 0)
    return;

  // The loader takes the upper half of the limit, up to 'highest'; the program
  // gets what is below.
  rlim_t top = ceiling(rl);
#ifdef __linux__
  const rlim_t highest = 1 << 15;
#else
  // the FILE of a BSD libc holds a descriptor in a short: fdopen fails from
  // 32768 on
  const rlim_t highest = 1 << 14;
#endif
  lowestOwnFd = (int)std::min<rlim_t>(top / 2, highest);

  if (rl.rlim_cur > (rlim_t)lowestOwnFd) {
    rl.rlim_cur = (rlim_t)lowestOwnFd;
    setrlimit(RLIMIT_NOFILE, &rl);
  }

  allowPoll();
}

int fdBase() { return lowestOwnFd; }

LoaderFdLimit::LoaderFdLimit() {
  std::lock_guard<std::mutex> l(limitMutex);
  rlimit rl;

  if (raisedCount++ == 0 && getrlimit(RLIMIT_NOFILE, &rl) == 0) {
    programLimit = rl.rlim_cur;
    rl.rlim_cur = ceiling(rl);
    setrlimit(RLIMIT_NOFILE, &rl);
  }
}

LoaderFdLimit::~LoaderFdLimit() {
  int e = errno;
  std::lock_guard<std::mutex> l(limitMutex);
  rlimit rl;

  if (--raisedCount == 0 && getrlimit(RLIMIT_NOFILE, &rl) == 0) {
    rl.rlim_cur = programLimit;
    setrlimit(RLIMIT_NOFILE, &rl);
  }

  errno = e;
}

LowFdsTaken::LowFdsTaken() {
  // 'high' is what is duplicated into every free number below lowestOwnFd.
  const int high = loaderFd(open("/dev/null", O_RDONLY | O_CLOEXEC));

  if (high < lowestOwnFd) { // no descriptor left
    close(high);
    return;
  }

  for (int fd; (fd = dup(high)) >= 0;) {
    if (fd >= lowestOwnFd) {
      close(fd);
      break;
    }

    taken.push_back(fd);
  }

  close(high);
}

LowFdsTaken::~LowFdsTaken() {
  int e = errno;

  for (int fd : taken)
    close(fd);

  errno = e;
}

int programFd(int fd) {
  rlimit rl;

  if (fd >= 0 && getrlimit(RLIMIT_NOFILE, &rl) == 0 &&
      (rlim_t)fd >= rl.rlim_cur) {
    close(fd);
    errno = EMFILE;
    return -1;
  }

  return fd;
}

int loaderFd(int fd) {
  if (fd < 0 || fd >= lowestOwnFd)
    return fd;

  LoaderFdLimit raised;
  int high = fcntl(fd, F_DUPFD_CLOEXEC, lowestOwnFd);

  if (high < 0)
    return fd;

  close(fd);
  return high;
}

bool isClosedFdPath(const char *path) {
  for (const char *dir : {"/dev/fd/", "/proc/self/fd/"}) {
    size_t n = strlen(dir);

    if (!strncmp(path, dir, n)) {
      char *end;
      long fd = strtol(path + n, &end, 10);
      return end != path + n && !*end &&
             (fd >= lowestOwnFd || fcntl((int)fd, F_GETFD) < 0);
    }
  }

  return false;
}
