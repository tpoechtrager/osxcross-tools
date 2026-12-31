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

// struct stat of Darwin from a file of the host, the path of a descriptor, and
// the directory descriptors of the *at calls. The C library of the runtime
// (macho-runtime/libc/file/file-fs.c) builds the structs of the SDK.
#include "support/fds.h"
#include "core/machine.h"
#include "host.h"
#include "support/path.h"
#include "system-version.h"
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/magic.h>
#include <sys/vfs.h>
#else
#include <sys/param.h>
#include <sys/mount.h>
#endif

int hostStat(int dirfd, const char *path, bool nofollow, int64_t *v) {
  if (path && isClosedFdPath(path))
    return EBADF;

  bool slash = false;

  if (isSystemVersionPath(path, &slash)) {
    int fd = systemVersionDescriptor();
    return slash ? ENOTDIR : fd < 0 ? -fd : hostStat(fd, nullptr, false, v);
  }

#ifdef __linux__
  struct statx sx;
  int f = nofollow ? AT_SYMLINK_NOFOLLOW : 0;

  if (!path) {
    path = "";
    f |= AT_EMPTY_PATH;
  }

  if (statx(dirfd, path, f, STATX_BASIC_STATS | STATX_BTIME, &sx) < 0)
    return errno;

  // Darwin has no links to an anonymous pipe, which tells it from a FIFO in the
  // file system.
  struct statfs fs;

  if (S_ISFIFO(sx.stx_mode) && (f & AT_EMPTY_PATH) &&
      fstatfs(dirfd, &fs) == 0 && fs.f_type == PIPEFS_MAGIC) {
    sx.stx_nlink = 0;
  }

  bool birth = sx.stx_mask & STATX_BTIME;
  const struct statx_timestamp &b = birth ? sx.stx_btime : sx.stx_mtime;
  int64_t r[20] = {
      darwinDevice(makedev(sx.stx_dev_major, sx.stx_dev_minor)),
      (int64_t)sx.stx_ino,
      (int64_t)sx.stx_mode,
      (int64_t)sx.stx_nlink,
      (int64_t)sx.stx_uid,
      (int64_t)sx.stx_gid,
      darwinRdev(makedev(sx.stx_rdev_major, sx.stx_rdev_minor), sx.stx_mode),
      (int64_t)sx.stx_size,
      sx.stx_atime.tv_sec,
      sx.stx_atime.tv_nsec,
      sx.stx_mtime.tv_sec,
      sx.stx_mtime.tv_nsec,
      sx.stx_ctime.tv_sec,
      sx.stx_ctime.tv_nsec,
      b.tv_sec,
      b.tv_nsec,
      (int64_t)sx.stx_blksize,
      (int64_t)sx.stx_blocks,
      0,
      0};
#else
  struct stat st;
  int rc = path ? fstatat(dirfd, path, &st, nofollow ? AT_SYMLINK_NOFOLLOW : 0)
                : fstat(dirfd, &st);

  if (rc < 0)
    return errno;

#ifdef __APPLE__
  const struct timespec &at = st.st_atimespec;
  const struct timespec &mt = st.st_mtimespec;
  const struct timespec &ct = st.st_ctimespec;
  const struct timespec &bt = st.st_birthtimespec;
  int64_t fl = st.st_flags, gen = st.st_gen;
#else
  const struct timespec &at = st.st_atim;
  const struct timespec &mt = st.st_mtim;
  const struct timespec &ct = st.st_ctim;
#ifdef __FreeBSD__
  const struct timespec &bt = st.st_birthtim;
  int64_t fl = st.st_flags, gen = st.st_gen;
#else
  const struct timespec &bt = st.st_mtim;
  int64_t fl = 0, gen = 0;
#endif
#endif
  int64_t r[20] = {darwinDevice(st.st_dev),
                   (int64_t)st.st_ino,
                   (int64_t)st.st_mode,
                   (int64_t)st.st_nlink,
                   (int64_t)st.st_uid,
                   (int64_t)st.st_gid,
                   darwinRdev(st.st_rdev, st.st_mode),
                   (int64_t)st.st_size,
                   at.tv_sec,
                   at.tv_nsec,
                   mt.tv_sec,
                   mt.tv_nsec,
                   ct.tv_sec,
                   ct.tv_nsec,
                   bt.tv_sec,
                   bt.tv_nsec,
                   (int64_t)st.st_blksize,
                   (int64_t)st.st_blocks,
                   fl,
                   gen};
#endif
  ownSystemVersion(r);
  memcpy(v, r, sizeof r);
  return 0;
}

int hostDescriptorPath(int fd, std::string &path) {
#ifdef __APPLE__
  char buf[PATH_MAX];

  if (fcntl(fd, F_GETPATH, buf) < 0)
    return errno;

  path = buf;
#else
  char buf[4096];
  ssize_t n =
      readlink(fmt("/proc/self/fd/%d", fd).c_str(), buf, sizeof buf - 1);

  if (n < 0)
    return errno;

  // Pipes, sockets and anonymous inodes have names like "pipe:[123]". Darwin
  // has a path for vnodes only.
  if (buf[0] != '/')
    return EBADF;

  path.assign(buf, n);
#endif
  return 0;
}

bool Syscalls::hostFd(int64_t fd, int &out) {
  if (fd == darwin::AtFdCwd) {
    out = AT_FDCWD;
    return true;
  }

  if (fd < 0 || fd >= 0x80000000ll || descriptors.belongsToLoader(fd))
    return false;

  out = (int)fd;
  return true;
}
