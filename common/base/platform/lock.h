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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_LOCK_H
#define OSXCROSS_COMMON_BASE_PLATFORM_LOCK_H

// Locks between processes. POSIX only: the win32 implementation cannot lock
// anything.

#include <string>

namespace platform {

// An exclusive lock of a directory (flock()), for programs that use the same
// lock; it does not keep anyone from changing the directory. The system drops
// it when this process ends, however it ends. Programs that this process
// starts do not inherit it.
class DirectoryLock {
public:
  DirectoryLock() : fd(-1) {}
  ~DirectoryLock() { unlock(); }
  DirectoryLock(const DirectoryLock &) = delete;
  DirectoryLock &operator=(const DirectoryLock &) = delete;

  // Does not wait. False with errno set: EWOULDBLOCK if someone has the lock,
  // also another object of this process. ESTALE if the directory is replaced
  // every time it is locked. Other values mean that the directory cannot be
  // opened or that the file system has no such locks, as with NFS.
  bool lock(const std::string &path);
  void unlock();

private:
  int fd;
};

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_LOCK_H
