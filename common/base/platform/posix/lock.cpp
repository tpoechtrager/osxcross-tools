/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/platform/lock.h"

#include <cerrno>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace platform {

bool DirectoryLock::lock(const std::string &path) {
  unlock();

  // The limit is for file systems whose inode numbers change.
  for (int attempt = 0; attempt < 100; ++attempt) {
    fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);

    if (fd < 0)
      return false;

    int result;

    while ((result = flock(fd, LOCK_EX | LOCK_NB)) != 0 && errno == EINTR) {
    }

    struct stat locked;
    struct stat current;

    if (result == 0 && fstat(fd, &locked) == 0 &&
        stat(path.c_str(), &current) == 0) {
      if (locked.st_dev == current.st_dev && locked.st_ino == current.st_ino)
        return true;

      // The one who had the lock replaced the directory.
      unlock();
      continue;
    }

    const int error = errno;
    unlock();
    errno = error;
    return false;
  }

  errno = ESTALE;
  return false;
}

void DirectoryLock::unlock() {
  if (fd >= 0)
    close(fd);

  fd = -1;
}

} // namespace platform
