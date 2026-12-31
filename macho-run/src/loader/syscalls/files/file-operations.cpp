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

// FILE_OP: the operations on files and directories below 32.
#include "core/host-wait.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-at.h"
#include "syscalls/files/file-calls.h"
#include "syscalls/iov.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/system/memory-info.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <cstdio>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

namespace {

// pwrite and pwritev of Darwin write at OFF also with O_APPEND, those of Linux
// append. Kernels before 6.9 have no flag for that and append.
ssize_t writeAt(int fd, const iovec *iov, int count, off_t off) {
#ifdef __linux__
#ifndef RWF_NOAPPEND
#define RWF_NOAPPEND 0x20
#endif
  if (off >= 0) { // pwritev2 takes -1 as the current position
    ssize_t n = pwritev2(fd, iov, count, off, RWF_NOAPPEND);

    if (n >= 0 || (errno != EOPNOTSUPP && errno != ENOSYS && errno != EINVAL))
      return n;
  }
#endif
  return pwritev(fd, iov, count, off);
}

// The errno of Darwin for a call of the host that returned whether it worked.
int64_t hostResult(bool ok) { return ok ? 0 : fileError(errno); }

} // namespace

int64_t FileCalls::readAt(int64_t fd, int64_t buf, int64_t count, int64_t off,
                          int64_t &result) {
  Memory &m = machine.mem();
  if (count < 0 || count > (1ll << 31))
    return darwin::INVALID_ARGUMENT;

  HostBuffer data(m, buf, count, true);
  ssize_t n = unlocked(machine,
                       [&] { return pread((int)fd, data.data(), count, off); });

  if (n < 0)
    return fileError(errno);

  if (!data.filled(n))
    return fileError(EFAULT);

  result = n;

  return 0;
}

int64_t FileCalls::writeData(int64_t fd, int64_t buf, int64_t count,
                             int64_t off, int64_t &result) {
  Memory &m = machine.mem();
  HostBuffer data(m, buf, count, false);

  if (!data.valid())
    return fileError(EFAULT);

  iovec one = {data.data(), (size_t)count};
  ssize_t n = unlocked(machine, [&] { return writeAt((int)fd, &one, 1, off); });

  if (n < 0)
    return fileError(errno);

  result = n;

  return 0;
}

// preadv and pwritev: FD, the struct iovec array, its length, the offset
int64_t FileCalls::vectorAt(bool reading, int64_t fd, int64_t buf,
                            int64_t count, int64_t off, int64_t &result) {
  HostIov iov;

  // Darwin needs a vector
  if (off < 0 || !count || !iov.load(machine, buf, count, reading))
    return fileError(iov.fault ? EFAULT : EINVAL);

  ssize_t n = unlocked(machine, [&] {
    return reading ? preadv((int)fd, iov.data(), iov.count(), off)
                   : writeAt((int)fd, iov.data(), iov.count(), off);
  });

  if (n < 0)
    return fileError(errno);

  if (reading && !iov.filled(n))
    return fileError(EFAULT);

  result = n;

  return 0;
}

int64_t FileCalls::truncateFile(int64_t fd, int64_t off) {
  Memory &m = machine.mem();
  struct stat st;

  if (space.hasPrivateMaps() && fstat((int)fd, &st) == 0)
    space.beforeCut(st, (uint64_t)off);

  bool ok = ftruncate((int)fd, off) == 0;

  // Darwin ignores a new size of a device that is open for writing, Linux
  // refuses it.
  if (!ok && errno == EINVAL && off >= 0 && fstat((int)fd, &st) == 0 &&
      S_ISCHR(st.st_mode)) {
    ok = (fcntl((int)fd, F_GETFL) & O_ACCMODE) != O_RDONLY;
    errno = EINVAL;
  }

  m.filesCut();
  return ok ? 0 : fileError(errno);
}

int64_t FileCalls::truncatePath(int64_t buf, int64_t off) {
  Memory &m = machine.mem();
  struct stat st;

  if (space.hasPrivateMaps() && stat(m.path(buf).c_str(), &st) == 0)
    space.beforeCut(st, (uint64_t)off);

  const bool ok = truncate(m.path(buf).c_str(), off) == 0;
  m.filesCut();
  return ok ? 0 : fileError(errno);
}

// utimensat: access and modification time in ns, -1 now, -2 unchanged
int64_t FileCalls::setTimes(int64_t buf, int64_t count, int64_t off) {
  Memory &m = machine.mem();
  std::string path = m.path(buf);
  struct timespec ts[2];
  int64_t v[2] = {count, off};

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
    }
  }

  struct stat st;
  const bool ok = stat(path.c_str(), &st) == 0 &&
                  utimensat(AT_FDCWD, path.c_str(), ts, 0) == 0;
  return ok ? 0 : fileError(errno);
}

// readlink(path, out at 'count', size 'off'); no NUL
int64_t FileCalls::readLink(int64_t buf, int64_t count, int64_t off,
                            int64_t &result) {
  Memory &m = machine.mem();
  if (off < 0 || off > (1 << 20))
    return darwin::INVALID_ARGUMENT;

  if (isSystemVersionPath(m.path(buf).c_str())) // no link
    return fileError(EINVAL);

  std::vector<char> out((size_t)off + 1);
  // Darwin accepts a buffer of size 0 and returns 0; Linux fails with EINVAL.
  ssize_t n = readlink(m.path(buf).c_str(), out.data(), off ? (size_t)off : 1);

  if (n > 0 && !off)
    n = 0;

  if (n < 0)
    return fileError(errno);

  if (n)
    m.mustStore(count, out.data(), (size_t)n);

  result = n;

  return 0;
}

// The operations that rename, make and remove entries or set their mode.
int64_t FileCalls::changeEntry(FileOp operation, int64_t fd, int64_t buf,
                               int64_t count, int64_t off) {
  Memory &m = machine.mem();
  int64_t error = 0;

  switch (operation) {
  case FileOp::RENAME: {
    std::string from = m.path(buf), to = m.path(count);

    error = hostResult(unlocked(machine, [&] {
                         return rename(from.c_str(), to.c_str());
                       }) == 0);
    break;
  }

  case FileOp::CHMOD:
    error = hostResult(chmod(m.path(buf).c_str(), (mode_t)(off & 07777)) == 0);
    break;

  case FileOp::FCHMOD:
    error = hostResult(fchmod((int)fd, (mode_t)(off & 07777)) == 0);
    break;

  case FileOp::RMDIR:
    error = hostResult(rmdir(m.path(buf).c_str()) == 0);
    break;

  case FileOp::MKDIR:
    error = hostResult(mkdir(m.path(buf).c_str(), (mode_t)(off & 07777)) == 0);
    break;

  case FileOp::CHDIR:
    error = hostResult(chdir(m.path(buf).c_str()) == 0);
    break;

  case FileOp::SYMLINK: // symlink(target, linkpath)
    error =
        hostResult(symlink(m.cstring(buf).c_str(), m.path(count).c_str()) == 0);
    break;

  case FileOp::LINK: // link(existing, new)
    // Darwin links the file that a symbolic link names, Linux the symbolic link
    // itself.
    error = hostResult(linkat(AT_FDCWD, m.path(buf).c_str(), AT_FDCWD,
                              m.path(count).c_str(), AT_SYMLINK_FOLLOW) == 0);
    break;

  default: // operation() sends no other
    return darwin::INVALID_ARGUMENT;
  }

  return error;
}

// pread, pwrite, ftruncate, rename, chmod, fchmod, truncate, utimensat, rmdir,
// mkdir, memory available, chdir
int64_t FileCalls::operation(uint64_t r0) {
  Memory &m = machine.mem();
  int64_t b[6];
  m.mustRead(r0, b, 48);
  int64_t op = b[0], fd = b[1], buf = b[2], count = b[3], off = b[4];
  const auto operation = static_cast<FileOp>(op);

  if (op >= 32) // the calls of files/file-at.cpp
    return FileAt(machine, descriptors, files, r0, b).run();

  if ((operation == FileOp::PREAD || operation == FileOp::PWRITE ||
       operation == FileOp::FTRUNCATE || operation == FileOp::FCHMOD ||
       operation == FileOp::LIST_DIR || operation == FileOp::READ_DIR ||
       operation == FileOp::ADVANCE_DIR || operation == FileOp::PREADV ||
       operation == FileOp::PWRITEV) &&
      descriptors.belongsToLoader(fd)) {
    return darwin::BAD_DESCRIPTOR;
  }

  int64_t result = 0;
  int64_t error = 0; // of Darwin

  switch (operation) {
  case FileOp::PREAD:
    error = readAt(fd, buf, count, off, result);
    break;

  case FileOp::PWRITE:
    error = writeData(fd, buf, count, off, result);
    break;

  case FileOp::PREADV:
  case FileOp::PWRITEV:
    error = vectorAt(operation == FileOp::PREADV, fd, buf, count, off, result);
    break;

  case FileOp::FTRUNCATE:
    error = truncateFile(fd, off);
    break;

  case FileOp::TRUNCATE:
    error = truncatePath(buf, off);
    break;

  case FileOp::UTIMENSAT:
    error = setTimes(buf, count, off);
    break;

  case FileOp::RENAME:
  case FileOp::CHMOD:
  case FileOp::FCHMOD:
  case FileOp::RMDIR:
  case FileOp::MKDIR:
  case FileOp::CHDIR:
  case FileOp::SYMLINK:
  case FileOp::LINK:
    error = changeEntry(operation, fd, buf, count, off);
    break;

  case FileOp::LIST_DIR:
    error = listDirectory(fd, buf, count, result);
    break;

  case FileOp::READ_DIR:
    error = readDirectory(fd, buf, count, off, result);
    break;

  case FileOp::ADVANCE_DIR:
    error = advanceDirectory(fd, count, off, result);
    break;

  case FileOp::READLINK:
    error = readLink(buf, count, off, result);
    break;

  // bytes of memory that a program can use, for host_statistics64
  case FileOp::MEM_AVAILABLE:
    result = availableMemory();
    break;

  default:
    return darwin::INVALID_ARGUMENT;
  }

  if (error)
    return error;

  m.mustStore(r0 + 40, &result, 8);
  return 0;
}
