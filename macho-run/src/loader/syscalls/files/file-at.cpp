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

// The operations of FILE_OP from 32 on (Syscalls::sysFileAt): the calls with a
// directory descriptor, and fcntl, flock, fsync, statfs, fchdir and umask.

#include "core/machine.h"
#include "support/fds.h"
#include "syscalls/host.h"
#include "syscalls/system-version.h"
#include "support/path.h"
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/magic.h>
#include <sys/vfs.h>
#else
#include <sys/param.h>
#include <sys/mount.h>
#endif

namespace {
// The operations of FILE_OP (files.cpp) from 32 on: request block
// {op, fd, a, b, c, extra}, the result goes into the last word.
enum class AtOp : int64_t {
  OPENAT = 32,
  MKDIRAT = 33,
  UNLINKAT = 34,
  RENAMEAT = 35,
  SYMLINKAT = 36,
  READLINKAT = 37,
  LINKAT = 38,
  FCHMODAT = 39,
  FCHOWNAT = 40,
  UTIMENSAT = 41,
  FACCESSAT = 42,
  FCNTL = 43,
  FLOCK = 44,
  FSYNC = 45,
  STATFS = 46,
  FCHDIR = 47,
  UMASK = 48,
  MKFIFOAT = 49,
};

int hostAtFlags(int flags) {
  int hf = 0;

  if (flags & darwin::SYMLINK_NO_FOLLOW)
    hf |= AT_SYMLINK_NOFOLLOW;

#ifdef AT_SYMLINK_FOLLOW
  if (flags & darwin::SYMLINK_FOLLOW)
    hf |= AT_SYMLINK_FOLLOW;
#endif

  if (flags & darwin::REMOVE_DIR)
    hf |= AT_REMOVEDIR;

#ifdef AT_EACCESS
  if (flags & darwin::EACCESS)
    hf |= AT_EACCESS;
#endif

  return hf;
}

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
} // namespace

void Syscalls::sysFileAt(uint64_t r0, int64_t *b) {
  Memory &m = machine.mem();
  const auto op = static_cast<AtOp>(b[0]);
  const int64_t fdArg = b[1], buf = b[2], count = b[3], off = b[4],
                extra = b[5];
  int dirfd = AT_FDCWD, dirfd2 = AT_FDCWD;
  int64_t result = 0;
  bool ok = true;
  auto badFd = [&] { machine.setRet(darwin::BAD_DESCRIPTOR); };

  // A directory descriptor does not matter for an absolute path.
  auto dirFor = [&](int64_t fd, int64_t pathAddr, int &out) {
    uint8_t c = 0;

    if (pathAddr && m.read(pathAddr, &c, 1) && c == '/') {
      out = AT_FDCWD;
      return true;
    }

    return hostFd(fd, out);
  };

  switch (op) {
  case AtOp::OPENAT: {
    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    int fd = files.openHost(dirfd, m.path(buf).c_str(), (uint64_t)count,
                            (uint64_t)off);

    if (fd < 0) {
      errno = -fd;
      ok = false;
    } else {
      result = fd;
    }

    break;
  }

  case AtOp::MKDIRAT:
    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    ok = mkdirat(dirfd, m.path(buf).c_str(), (mode_t)(off & 07777)) == 0;
    break;

  case AtOp::MKFIFOAT:
    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    ok = mkfifoat(dirfd, m.path(buf).c_str(), (mode_t)(off & 07777)) == 0;
    break;

  case AtOp::UNLINKAT:
    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    if (count & ~(int64_t)darwin::REMOVE_DIR) {
      errno = EINVAL;
      ok = false;
    } else {
      ok = unlinkat(dirfd, m.path(buf).c_str(), hostAtFlags((int)count)) == 0;

      if (!ok && errno == EISDIR && !(count & darwin::REMOVE_DIR))
        errno = EPERM; // Darwin refuses to unlink a directory with EPERM
    }

    break;

  case AtOp::RENAMEAT:
    if (!dirFor(fdArg, buf, dirfd) || !dirFor(off, count, dirfd2))
      return badFd();

    {
      std::string from = m.path(buf), to = m.path(count);

      ok = machine.unlocked([&] {
        return renameat(dirfd, from.c_str(), dirfd2, to.c_str());
      }) == 0;
    }

    break;

  case AtOp::SYMLINKAT: // symlinkat(target = buf, dirfd, linkpath = count)
    if (!dirFor(fdArg, count, dirfd))
      return badFd();

    ok = symlinkat(m.cstring(buf).c_str(), dirfd, m.path(count).c_str()) == 0;
    break;

  // readlinkat(dirfd, path, out = count, size = off); no NUL
  case AtOp::READLINKAT: {
    if (off < 0 || off > (1 << 20)) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    if (isSystemVersionPath(m.path(buf).c_str())) { // no link
      errno = EINVAL;
      ok = false;
      break;
    }

    std::vector<char> out((size_t)off + 1);
    // Darwin accepts a buffer of size 0 and returns 0; Linux fails with EINVAL.
    ssize_t n = readlinkat(dirfd, m.path(buf).c_str(), out.data(),
                           off ? (size_t)off : 1);

    if (n > 0 && !off)
      n = 0;

    if (n < 0) {
      ok = false;
      break;
    }

    if (n)
      m.mustStore(count, out.data(), (size_t)n);

    result = n;
    break;
  }

  case AtOp::LINKAT:
    if (!dirFor(fdArg, buf, dirfd) || !dirFor(off, count, dirfd2))
      return badFd();

    if (extra & ~(int64_t)darwin::SYMLINK_FOLLOW) {
      errno = EINVAL;
      ok = false;
    } else {
      ok = linkat(dirfd, m.path(buf).c_str(), dirfd2, m.path(count).c_str(),
                  hostAtFlags((int)extra)) == 0;
    }

    break;

  case AtOp::FCHMODAT: // mode = off, flags = count; no path: fchmod
    if (!buf) {
      ok = fchmod((int)fdArg, (mode_t)(off & 07777)) == 0;
    } else if (!dirFor(fdArg, buf, dirfd)) {
      return badFd();
    } else if (count & ~(int64_t)darwin::SYMLINK_NO_FOLLOW) {
      errno = EINVAL;
      ok = false;
    } else {
      ok = fchmodat(dirfd, m.path(buf).c_str(), (mode_t)(off & 07777),
                    hostAtFlags((int)count)) == 0;
    }

    break;

  case AtOp::FCHOWNAT: // uid = count, gid = off, flags = extra; no path: fchown
    if (!buf) {
      ok = fchown((int)fdArg, (uid_t)count, (gid_t)off) == 0;
    } else if (!dirFor(fdArg, buf, dirfd)) {
      return badFd();
    } else if (extra & ~(int64_t)darwin::SYMLINK_NO_FOLLOW) {
      errno = EINVAL;
      ok = false;
    } else {
      ok = fchownat(dirfd, m.path(buf).c_str(), (uid_t)count, (gid_t)off,
                    hostAtFlags((int)extra)) == 0;
    }

    break;

  // access and modification time in ns, -1 now, -2 unchanged; no path: futimens
  case AtOp::UTIMENSAT: {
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

        if (ts[i].tv_nsec < 0) {
          ts[i].tv_sec--;
          ts[i].tv_nsec += 1000000000;
        }
      }
    }

    if (!buf) {
      ok = futimens((int)fdArg, ts) == 0;
    } else if (!dirFor(fdArg, buf, dirfd)) {
      return badFd();
    } else if (extra & ~(int64_t)darwin::SYMLINK_NO_FOLLOW) {
      errno = EINVAL;
      ok = false;
    } else {
      ok = utimensat(dirfd, m.path(buf).c_str(), ts, hostAtFlags((int)extra)) ==
           0;
    }

    break;
  }

  case AtOp::FACCESSAT: // mode = count, flags = off
    if (!dirFor(fdArg, buf, dirfd))
      return badFd();

    if (off & ~(int64_t)(darwin::EACCESS | darwin::SYMLINK_NO_FOLLOW)) {
      errno = EINVAL;
      ok = false;
    } else {
      // Darwin ignores mode bits other than R_OK, W_OK and X_OK.
      std::string path =
          count & W_OK ? m.path(buf) : hostPathToRead(m.path(buf));

      bool slash = false;

      if (isClosedFdPath(path.c_str())) {
        errno = EBADF;
        ok = false;
      } else if (isSystemVersionPath(path.c_str(), &slash)) {
        errno = slash ? ENOTDIR : accessSystemVersion((int)(count & 7));
        ok = !errno;
      } else {
        ok = faccessat(dirfd, path.c_str(), (int)(count & 7),
                       hostAtFlags((int)off)) == 0;
      }
    }

    break;

  case AtOp::FCNTL: {
    int64_t interrupted = 0;
    fcntlCall((int)fdArg, (int)count, off, result, ok, interrupted);

    if (interrupted) {
      machine.setRet(-interrupted);
      return;
    }

    break;
  }

  // flock(fd, operation) with the values of Darwin (the same as on Linux)
  case AtOp::FLOCK: {
    int fd = (int)fdArg;

    if (fd < 0 || descriptors.belongsToLoader(fd))
      return badFd();

    // Darwin tests LOCK_UN first, then LOCK_EX, then LOCK_SH; an operation with
    // none of them is EBADF.
    int how = (int)count, op = how & LOCK_NB;

    if (how & LOCK_UN)
      op |= LOCK_UN;
    else if (how & LOCK_EX)
      op |= LOCK_EX;
    else if (how & LOCK_SH)
      op |= LOCK_SH;
    else
      return badFd();

    int rc;

    if (op & (LOCK_NB | LOCK_UN)) {
      rc = flock(fd, op);
    } else if (int64_t g = machine.blockingCall(
                   true, rc, [&] { return flock(fd, op); },
                   [&] { return flock(fd, op | LOCK_NB); })) {
      machine.setRet(-g);
      return;
    }

    ok = rc == 0;
    break;
  }

  // count: 0 fsync, 1 fdatasync, 2 fsync that asks the drive to flush
  case AtOp::FSYNC: {
    int fd = (int)fdArg;

    if (fd < 0 || descriptors.belongsToLoader(fd))
      return badFd();

#ifdef __APPLE__
    ok = machine.unlocked([&] {
      return count == 2 ? fcntl(fd, F_FULLFSYNC) : fsync(fd);
    }) == 0;
#else
    ok = machine.unlocked(
             [&] { return count == 1 ? fdatasync(fd) : fsync(fd); }) == 0;

    // Linux refuses devices such as /dev/null, Darwin has nothing to do for
    // them.
    struct stat st;

    if (!ok && errno == EINVAL && fstat(fd, &st) == 0) {
      ok = S_ISCHR(st.st_mode);
      errno = EINVAL;
    }
#endif
    break;
  }

  // fd or (fd -1) the path in buf; the record goes to the address in off
  case AtOp::STATFS: {
    struct statfs sf;
    std::string where;
    int rc;

    if (fdArg >= 0) {
      if (descriptors.belongsToLoader(fdArg))
        return badFd();

      rc = fstatfs((int)fdArg, &sf);

      if (rc == 0 && hostDescriptorPath((int)fdArg, where))
        where = "/";
    } else {
      where = m.path(buf);
      rc = statfs(where.c_str(), &sf);

      if (rc == 0) {
        char real[PATH_MAX];
        where = realpath(where.c_str(), real) ? real : "/";
      }
    }

    if (rc < 0) {
      ok = false;
      break;
    }

    // 13 words, then fstypename[16], mntonname[1024] and mntfromname[1024] (the
    // record of file-fs.c)
    uint8_t rec[13 * 8 + 16 + 1024 + 1024] = {0};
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
    w[11] = sf.f_flags & (MNT_RDONLY | MNT_SYNCHRONOUS | MNT_NOEXEC |
                          MNT_NOSUID | MNT_UNION | MNT_ASYNC | MNT_EXPORTED |
                          MNT_LOCAL | MNT_QUOTA | MNT_ROOTFS | MNT_NOATIME);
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
    m.mustStore(off, rec, sizeof rec);
    break;
  }

  case AtOp::FCHDIR: {
    int fd = (int)fdArg;

    if (fd < 0 || descriptors.belongsToLoader(fd))
      return badFd();

    ok = fchdir(fd) == 0;
    break;
  }

  case AtOp::UMASK:
    result = umask((mode_t)(off & 0777));
    break;

  default:
    machine.setRet(darwin::INVALID_ARGUMENT);
    return;
  }

  if (!ok) {
    machine.setRet(fileError(errno));
    return;
  }

  m.mustStore(r0 + 40, &result, 8);
  machine.setRet(0);
}
