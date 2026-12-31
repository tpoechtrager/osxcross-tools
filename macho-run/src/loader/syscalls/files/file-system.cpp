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

// statfs and fstatfs: struct statfs of Darwin from a file system of the host.
// statvfs and the other functions that use them are in the runtime
// (macho-runtime/libc/file/file-fs.c).

#include "core/machine.h"
#include "support/own-descriptors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-at.h"
#include "syscalls/files/host-stat.h"
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#ifdef __linux__
#include <sys/vfs.h>
#else
#include <sys/param.h>
#include <sys/mount.h>
#endif

namespace {
#ifdef __linux__
// The mount that holds PATH: the longest mount point that is a prefix of it.
void mountOf(const std::string &path, char *from, char *on, char *type) {
  LoaderFdLimit raised;
  FILE *f = fopen("/proc/self/mounts", "r");
  size_t best = 0;

  if (!f)
    return;

  char line[4096];

  while (fgets(line, sizeof line, f)) {
    char dev[1024], dir[1024], fs[64];

    if (sscanf(line, "%1023s %1023s %63s", dev, dir, fs) != 3)
      continue;

    std::string d = dir;
    size_t n = d.size();

    if (path.compare(0, n, d) == 0 &&
        (n == 1 || path.size() == n || path[n] == '/') && n >= best) {
      best = n;
      snprintf(from, 1024, "%s", dev);
      snprintf(on, 1024, "%s", dir);
      snprintf(type, 16, "%.15s", fs);
    }
  }

  fclose(f);
}
#endif

// The record of statfs for the runtime (macho-runtime/libc/file/file-fs.c)
// from 'sf', the file system that holds the path 'where'. 'rec' is zeroed.
void fileSystemRecord(const struct statfs &sf, const std::string &where,
                      uint8_t *rec) {
  // struct fsrec of file-fs.c: 13 words, then fstypename[16], mntonname[1024]
  // and mntfromname[1024]. The words are bsize, iosize, blocks, bfree, bavail,
  // files, ffree, the two of fsid, owner, type, flags and subtype.
  int64_t w[13] = {0};
#ifdef __linux__
  w[0] = sf.f_bsize;
  w[1] = sf.f_bsize;
  w[7] = sf.f_fsid.__val[0];
  w[8] = sf.f_fsid.__val[1];
  w[10] = sf.f_type;
  // ST_RDONLY 1, ST_NOSUID 2, ST_NODEV 4, ST_NOEXEC 8, ST_SYNCHRONOUS 16
  // become MNT_RDONLY 1, MNT_NOSUID 8, MNT_NODEV 0x10, MNT_NOEXEC 4,
  // MNT_SYNCHRONOUS 2.
  w[11] = ((sf.f_flags & 1) ? 1 : 0) | ((sf.f_flags & 2) ? 8 : 0) |
          ((sf.f_flags & 4) ? 0x10 : 0) | ((sf.f_flags & 8) ? 4 : 0) |
          ((sf.f_flags & 16) ? 2 : 0);
  mountOf(where, (char *)rec + 13 * 8 + 16 + 1024, (char *)rec + 13 * 8 + 16,
          (char *)rec + 13 * 8);
#else // the names and the common flags of a BSD host are those of Darwin
  w[0] = sf.f_bsize;
  w[1] = sf.f_iosize;
  w[7] = sf.f_fsid.val[0];
  w[8] = sf.f_fsid.val[1];
  w[9] = sf.f_owner;
#ifdef __FreeBSD__
  // Its other bits mean something else on Darwin, such as MNT_NFS4ACLS, which
  // is MNT_NODEV there.
  w[11] = sf.f_flags & (MNT_RDONLY | MNT_SYNCHRONOUS | MNT_NOEXEC | MNT_NOSUID |
                        MNT_UNION | MNT_ASYNC | MNT_EXPORTED | MNT_LOCAL |
                        MNT_QUOTA | MNT_ROOTFS | MNT_NOATIME);
#else
  w[11] = sf.f_flags;
#endif
#ifdef __APPLE__
  w[10] = sf.f_type;
  w[12] = sf.f_fssubtype;
#endif
  snprintf((char *)rec + 13 * 8, 16, "%s", sf.f_fstypename);
  snprintf((char *)rec + 13 * 8 + 16, 1024, "%s", sf.f_mntonname);
  snprintf((char *)rec + 13 * 8 + 16 + 1024, 1024, "%s", sf.f_mntfromname);
#endif
  w[2] = (int64_t)sf.f_blocks;
  w[3] = (int64_t)sf.f_bfree;
  w[4] = (int64_t)sf.f_bavail;
  w[5] = (int64_t)sf.f_files;
  w[6] = (int64_t)sf.f_ffree;
  memcpy(rec, w, sizeof w);
}
} // namespace

// statfs(path, buf) and fstatfs(fd, buf). Linux has no names of the mount in
// its struct, so they come from /proc/self/mounts and the path of the file.
// A descriptor without a path, such as a pipe, is given that of '/'.
int64_t FileAt::statFileSystem(int64_t fd, uint64_t path, uint64_t record) {
  Memory &m = machine.mem();
  struct statfs sf;
  std::string where;
  int rc;

  if (fd >= 0) {
    if (descriptors.belongsToLoader(fd))
      return darwin::BAD_DESCRIPTOR;

    rc = fstatfs((int)fd, &sf);

    if (rc == 0 && hostDescriptorPath((int)fd, where))
      where = "/";
  } else {
    where = m.path(path);
    rc = statfs(where.c_str(), &sf);

    if (rc == 0) {
      char real[PATH_MAX];
      where = realpath(where.c_str(), real) ? real : "/";
    }
  }

  if (rc < 0)
    return check(false);

  uint8_t rec[13 * 8 + 16 + 1024 + 1024] = {0};
  fileSystemRecord(sf, where, rec);
  m.mustStore(record, rec, sizeof rec);
  return 0;
}
