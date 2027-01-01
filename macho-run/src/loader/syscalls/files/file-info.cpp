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

// FILE_INFO (macho-runtime/libc/file/file-info.c): stat, access, realpath,
// getcwd, pread.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-calls.h"
#include "syscalls/files/host-stat.h"
#include "syscalls/system/host-math.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string>
#include <fcntl.h>
#include <unistd.h>

int64_t FileCalls::statInfo(FileInfo query, uint64_t r0, uint64_t r1) {
  Memory &m = machine.mem();
  int64_t v[20];
  int64_t a[3] = {darwin::AtFdCwd, 0, 0};
  int dirfd = AT_FDCWD, e;

  if (query == FileInfo::STAT_AT) {
    m.mustRead(r0, a, 24);

    uint8_t first = 0;
    bool absolute = m.read(a[1], &first, 1) && first == '/';

    if ((!absolute && !descriptors.hostDirectory(a[0], dirfd)) ||
        (a[2] & ~(int64_t)darwin::SYMLINK_NO_FOLLOW)) {
      return a[2] & ~(int64_t)darwin::SYMLINK_NO_FOLLOW
                 ? darwin::INVALID_ARGUMENT
                 : darwin::BAD_DESCRIPTOR;
    }

    e = hostStat(absolute ? AT_FDCWD : dirfd,
                 hostPathToRead(m.path(a[1])).c_str(),
                 (a[2] & darwin::SYMLINK_NO_FOLLOW) != 0, v);
  } else if (query == FileInfo::FSTAT) {
    if (descriptors.belongsToLoader((int)r0))
      return darwin::BAD_DESCRIPTOR;

    e = hostStat((int)r0, nullptr, false, v);
  } else {
    e = hostStat(AT_FDCWD, hostPathToRead(m.path(r0)).c_str(),
                 query == FileInfo::LSTAT, v);
  }

  if (e)
    return fileError(e);

  m.mustStore(r1, v, sizeof v);
  return 0;
}

// access(path, mode)
int64_t FileCalls::accessInfo(uint64_t r0, uint64_t r1) {
  Memory &m = machine.mem();
  std::string path = r1 & W_OK ? m.path(r0) : hostPathToRead(m.path(r0));

  if (isClosedFdPath(path.c_str()))
    return fileError(EBADF);

  bool slash = false;

  if (isSystemVersionPath(path.c_str(), &slash)) {
    int e = slash ? ENOTDIR : accessSystemVersion((int)(r1 & 7));

    if (e)
      return fileError(e);
  } else if (access(path.c_str(), (int)(r1 & 7)) < 0) {
    return fileError(errno);
  }

  return 0;
}

int64_t FileCalls::pathInfo(FileInfo query, uint64_t r0, uint64_t r1) {
  Memory &m = machine.mem();
  std::string path;

  if (query == FileInfo::DESCRIPTOR_PATH) {
    if (descriptors.belongsToLoader((int)r0))
      return darwin::BAD_DESCRIPTOR;

    int e = hostDescriptorPath((int)r0, path);

    if (e)
      return fileError(e);
  } else if (query == FileInfo::GET_CWD) {
    char buf[4096];

    if (!getcwd(buf, sizeof buf))
      return fileError(errno);

    path = buf;
  } else if (query == FileInfo::REALPATH &&
             isSystemVersionPath(m.path(r0).c_str())) {
    path = SystemVersionPath;
  } else if (query == FileInfo::REALPATH && isFrameworksPath(m.path(r0))) {
    path = FrameworksPath;
  } else if (query == FileInfo::EXECUTABLE_PATH) {
    path = machine.programInfo().executablePath;
  } else {
    char buf[4096];

    if (!realpath(hostPathToRead(m.path(r0)).c_str(), buf))
      return fileError(errno);

    path = buf;
  }

  if (path.size() + 1 > 1024)
    return darwin::NAME_TOO_LONG;

  m.mustStore(r1, path.c_str(), path.size() + 1);
  return 0;
}

int64_t FileCalls::preadInfo(uint64_t r0, uint64_t r1) {
  Memory &m = machine.mem();
  int64_t a[3];
  m.mustRead(r0, a, 24);

  if (descriptors.belongsToLoader(a[0]))
    return darwin::BAD_DESCRIPTOR;

  if (a[2] < 0 || a[2] > (1ll << 31))
    return darwin::INVALID_ARGUMENT;

  Bytes data(a[2]);
  ssize_t n = pread((int)a[0], data.mutableData(), data.size(), a[1]);

  if (n < 0)
    return fileError(errno);

  if (n)
    m.mustStore(r1, data.data(), n);

  return 0;
}

// Returns 0 or a Darwin errno; the answer goes to the program's memory.
int64_t FileCalls::info(uint64_t r0, uint64_t r1, uint64_t r2) {
  const auto query = static_cast<FileInfo>(r2);

  switch (query) {
  case FileInfo::STAT:
  case FileInfo::LSTAT:
  case FileInfo::FSTAT:
  case FileInfo::STAT_AT:
    return statInfo(query, r0, r1);

  case FileInfo::ACCESS:
    return accessInfo(r0, r1);

  case FileInfo::REALPATH:
  case FileInfo::GET_CWD:
  case FileInfo::EXECUTABLE_PATH:
  case FileInfo::DESCRIPTOR_PATH:
    return pathInfo(query, r0, r1);

  // math functions for programs that were statically linked with an older
  // runtime
  case FileInfo::MATH:
    return hostMath(machine.mem(), r0, r1);

  case FileInfo::GMTIME: // UTC, independent of host timezone
    return hostGmtime(machine.mem(), r0, r1);

  case FileInfo::PREAD:
    return preadInfo(r0, r1);

  default:
    return darwin::INVALID_ARGUMENT;
  }
}
