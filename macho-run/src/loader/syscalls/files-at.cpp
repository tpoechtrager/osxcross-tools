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

// File system calls with a directory descriptor, fcntl, locks, statfs and the
// full struct stat. The guest descriptors are host descriptors, so a directory
// descriptor goes to the host as it is. Flags, record layouts and errno values
// are those of Darwin; the C library of the runtime
// (macho-runtime/libc/file/file-fs.c) builds the structs of the SDK.
#include "support/fds.h"
#include "core/machine.h"
#include "host.h"
#include "support/path.h"
#include "system-version.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstddef>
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

enum DarwinFcntl {
  DARWIN_F_DUP_FD = 0,
  DARWIN_F_GET_FD = 1,
  DARWIN_F_SET_FD = 2,
  DARWIN_F_GET_FL = 3,
  DARWIN_F_SET_FL = 4,
  DARWIN_F_GET_OWN = 5,
  DARWIN_F_SET_OWN = 6,
  DARWIN_F_GETLK = 7,
  DARWIN_F_SETLK = 8,
  DARWIN_F_SETLKW = 9,
  DARWIN_F_FLUSH_DATA = 40,
  DARWIN_F_RD_AHEAD = 45,
  DARWIN_F_NO_CACHE = 48,
  DARWIN_F_GET_PATH = 50,
  DARWIN_F_FULL_FSYNC = 51,
  DARWIN_F_PREALLOCATE = 42,
  DARWIN_F_GLOBAL_NO_CACHE = 55,
  DARWIN_F_NO_DIRECT = 62,
  DARWIN_F_DUP_FD_CLOEXEC = 67,
  DARWIN_F_BARRIER_FSYNC = 85,
  DARWIN_F_OFD_SETLK = 90,
  DARWIN_F_OFD_SETLKW = 91,
  DARWIN_F_OFD_GETLK = 92,
  DARWIN_F_GET_PATH_NO_FIRMLINK = 102,
};

// Darwin's struct flock: off_t start, off_t len, pid_t pid, short type, short
// whence.
struct DarwinFlock {
  int64_t start;
  int64_t len;
  int32_t pid;
  int16_t type;
  int16_t whence;
};

int hostLockType(int t) {
  return t == 1 ? F_RDLCK : t == 3 ? F_WRLCK : F_UNLCK;
}

int darwinLockType(int t) { return t == F_RDLCK ? 1 : t == F_WRLCK ? 3 : 2; }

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

  if (fd < 0 || fd >= 0x80000000ll || (fd > 2 && !files.count((int)fd)))
    return false;

  out = (int)fd;
  return true;
}

int Syscalls::openHost(int dirfd, const char *path, uint64_t flags,
                       uint64_t mode) {
  int hf = hostOpenFlags(flags);
#ifdef __linux__
  if (flags & darwin::SYMLINK) // the link itself
    hf = O_PATH | O_NOFOLLOW;
#endif
  if (isClosedFdPath(path))
    return -EBADF;

  // O_SHLOCK, O_EXLOCK: locked at once
  const bool locks = flags & (darwin::SHARED_LOCK | darwin::EXCLUSIVE_LOCK);

  // not after the open, which may create or empty the file
  if (locks && !(flags & darwin::NON_BLOCK))
    beforeWait();

  std::string readable;

  if ((hf & O_ACCMODE) == O_RDONLY && !(hf & (O_CREAT | O_TRUNC))) {
    readable = hostPathToRead(path);
    path = readable.c_str();
  }

  bool slash = false;
  int fd;

  if (isSystemVersionPath(path, &slash)) {
    fd = slash ? -ENOTDIR : openSystemVersion(hostOpenFlags(flags));

    if (fd < 0)
      return fd;
  } else {
    auto openIt = [&] {
      return openat(dirfd, path, hf | O_CLOEXEC, (mode_t)(mode & 07777));
    };
    struct stat st;

    bool fifo = false;

    // Other opens can block too, on a slow file system. One that changes
    // nothing takes the lock only once.
    const bool changes = (hf & O_ACCMODE) != O_RDONLY || (hf & O_TRUNC);
    auto look = [&] {
      fifo = !(hf & O_NONBLOCK) && fstatat(dirfd, path, &st, 0) == 0 &&
             S_ISFIFO(st.st_mode);
      return fifo || changes ? -1 : openIt();
    };

    fd = changes ? look() : machine.unlocked(look);

    // The open of a FIFO waits for the other end, which may be another thread
    // of the program.
    if (fifo) {
      if (int64_t g = machine.blockingCall(true, fd, openIt))
        return (int)g;
    } else if (changes) {
      if (!privateMaps.empty() && fstatat(dirfd, path, &st, 0) == 0) {
        beforeWriting(st);

        if (hf & O_TRUNC)
          beforeCut(st, 0);
      }

      fd = machine.unlocked(openIt);

      if (hf & O_TRUNC)
        machine.mem().filesCut();
    }

    fd = programFd(fd);

    if (fd < 0) {
#ifdef __FreeBSD__
      // O_NOFOLLOW on a link fails with EMLINK there.
      if (errno == EMLINK && (hf & O_NOFOLLOW))
        return -ELOOP;
#endif
      return -errno;
    }
  }

  if (locks) {
    int op = (flags & darwin::EXCLUSIVE_LOCK) ? LOCK_EX : LOCK_SH;

    if (flags & darwin::NON_BLOCK)
      op |= LOCK_NB;

    // A signal can end the wait for the lock. With O_EXCL, a restarted call
    // would fail because the file exists.
    int rc;
    willNotBlock = op & LOCK_NB;

    if (int64_t g = machine.blockingCall(!(hf & O_EXCL), rc,
                                         [&] { return flock(fd, op); })) {
      close(fd);
      return (int)g;
    }

    if (rc < 0) {
      int e = errno;
      close(fd);
      return -e;
    }
  }

  files.insert(fd);

  if (flags & darwin::CLOSE_ON_EXEC)
    cloexec.insert(fd);
  else
    cloexec.erase(fd);

  return fd;
}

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

    int fd =
        openHost(dirfd, m.path(buf).c_str(), (uint64_t)count, (uint64_t)off);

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

    if (fd < 0 || (fd > 2 && !files.count(fd)))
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

    if (fd < 0 || (fd > 2 && !files.count(fd)))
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
      if (fdArg > 2 && !files.count((int)fdArg))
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

    if (fd < 0 || (fd > 2 && !files.count(fd)))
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

// fcntl with the commands and flag values of Darwin. ARG is an integer or the
// address of a guest structure. INTERRUPTED: what Machine::blockingCall
// returned when a signal ended the wait for a lock. fcntl(F_PREALLOCATE) of a
// fstore_t: flags, position mode, offset, length and the number of bytes
// allocated. As on macOS, the space comes after what the file already has, and
// the size of the file does not change.
void Syscalls::preallocate(int fd, uint64_t store, bool &ok) {
  Memory &m = machine.mem();
  struct FStore {
    uint32_t flags;
    int32_t mode;
    int64_t offset, length, allocated;
  } s;
  const int fromPhysicalEnd = 3; // F_PEOFPOSMODE
  struct stat st;
  auto fail = [&](int e) {
    errno = e;
    ok = false;
  };

  if (!m.read(store, &s, sizeof s))
    return fail(EFAULT);

  if (fstat(fd, &st) < 0)
    return fail(errno);

  if (!S_ISREG(st.st_mode))
    return fail(S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode) ? ENOTSUP : EBADF);

  if (s.mode != fromPhysicalEnd || s.offset || s.length < 0)
    return fail(EINVAL);

  s.allocated = s.length;

  if (s.length) {
#if defined(__linux__) && defined(FALLOC_FL_KEEP_SIZE)
    const int64_t end = std::max<int64_t>(st.st_blocks * 512ll, st.st_size);

    if (s.length > INT64_MAX - end)
      return fail(EFBIG);

    if (machine.unlocked([&] {
          return fallocate(fd, FALLOC_FL_KEEP_SIZE, end, s.length);
        }) < 0) {
      return fail(errno == EOPNOTSUPP ? ENOTSUP : errno);
    }
#elif defined(__APPLE__)
    fstore_t host = {s.flags, F_PEOFPOSMODE, 0, s.length, 0};

    if (fcntl(fd, F_PREALLOCATE, &host) < 0)
      return fail(errno);
#else
    return fail(ENOTSUP); // no call that keeps the size of the file
#endif
  }

  m.mustStore(store + offsetof(FStore, allocated), &s.allocated,
              sizeof s.allocated);
}

void Syscalls::fcntlCall(int fd, int cmd, int64_t arg, int64_t &result,
                         bool &ok, int64_t &interrupted) {
  Memory &m = machine.mem();
  auto fail = [&](int e) {
    errno = e;
    ok = false;
  };

  // A standard descriptor that the guest has closed is as bad as any other.
  if (fd < 0 || (!files.count(fd) && (fd > 2 || fcntl(fd, F_GETFD) < 0)))
    return fail(EBADF);

  switch (cmd) {
  case DARWIN_F_DUP_FD:
  // the host descriptor always has close-on-exec; the guest sees its own flag
  case DARWIN_F_DUP_FD_CLOEXEC: {
    int n = fcntl(fd, F_DUPFD_CLOEXEC, (int)arg);

    if (n < 0)
      return fail(errno);

    if (n > 2)
      files.insert(n);
    else // 0 to 2 are never close-on-exec on the host
      fcntl(n, F_SETFD, 0);

    if (sockets.count(fd))
      sockets.insert(n);
    else
      sockets.erase(n);

    // an option of the socket, which both descriptors share
    if (noSigpipe.count(fd))
      noSigpipe[n] = 1;
    else
      noSigpipe.erase(n);

    if (shutSides.count(fd))
      shutSides[n] = shutSides[fd];
    else
      shutSides.erase(n);

    if (cmd == DARWIN_F_DUP_FD_CLOEXEC)
      cloexec.insert(n);
    else
      cloexec.erase(n);

    result = n;
    return;
  }

  case DARWIN_F_GET_FD:
    result = cloexec.count(fd) ? 1 : 0;
    return;

  case DARWIN_F_SET_FD:
    if (arg & 1)
      cloexec.insert(fd);
    else
      cloexec.erase(fd);

    return;

  case DARWIN_F_GET_FL: {
    int f = fcntl(fd, F_GETFL);

    if (f < 0)
      return fail(errno);

    result = darwinStatusFlags(f);
    return;
  }

  case DARWIN_F_SET_FL: {
    int f = fcntl(fd, F_GETFL);

    if (f < 0)
      return fail(errno);

    f = (f & ~(O_APPEND | O_NONBLOCK | O_ASYNC)) | hostStatusFlags((int)arg);

    if (fcntl(fd, F_SETFL, f) < 0)
      return fail(errno);

    return;
  }

  case DARWIN_F_GET_OWN:
    result = fcntl(fd, F_GETOWN);

    if (result < 0)
      return fail(errno);

    return;

  case DARWIN_F_SET_OWN:
    if (fcntl(fd, F_SETOWN, (int)arg) < 0)
      return fail(errno);

    return;

  case DARWIN_F_GETLK:
  case DARWIN_F_SETLK:
  case DARWIN_F_SETLKW:
#ifdef F_OFD_SETLK
  case DARWIN_F_OFD_GETLK:
  case DARWIN_F_OFD_SETLK:
  case DARWIN_F_OFD_SETLKW:
#endif
  {
    DarwinFlock d;
    m.mustRead(arg, &d, sizeof d);

    if (d.type < 1 || d.type > 3 || d.whence < 0 || d.whence > 2)
      return fail(EINVAL);

    struct flock fl;
    memset(&fl, 0, sizeof fl);
    fl.l_type = hostLockType(d.type);
    fl.l_whence = d.whence;
    fl.l_start = d.start;
    fl.l_len = d.len;
    int hc, tryIt = F_SETLK;

    switch (cmd) {
    case DARWIN_F_GETLK:
      hc = F_GETLK;
      break;

    case DARWIN_F_SETLK:
      hc = F_SETLK;
      break;

    case DARWIN_F_SETLKW:
      hc = F_SETLKW;
      break;

#ifdef F_OFD_SETLK
    case DARWIN_F_OFD_GETLK:
      hc = F_OFD_GETLK;
      break;

    case DARWIN_F_OFD_SETLK:
      hc = F_OFD_SETLK;
      break;

    default:
      hc = F_OFD_SETLKW;
      tryIt = F_OFD_SETLK;
      break;
#endif
    }

    int rc;

    if (cmd == DARWIN_F_GETLK || cmd == DARWIN_F_SETLK) {
      rc = fcntl(fd, hc, &fl);
    } else if (int64_t g = machine.blockingCall(
                   true, rc, [&] { return fcntl(fd, hc, &fl); },
                   [&] { return fcntl(fd, tryIt, &fl); })) {
      interrupted = g;
      return;
    }

    if (rc < 0)
      return fail(errno);

    if (cmd == DARWIN_F_GETLK
#ifdef F_OFD_SETLK
        || cmd == DARWIN_F_OFD_GETLK
#endif
    ) {
      d.type = (int16_t)darwinLockType(fl.l_type);
      d.whence = (int16_t)fl.l_whence;
      d.start = fl.l_start;
      d.len = fl.l_len;
      d.pid = fl.l_type == F_UNLCK ? 0 : fl.l_pid;
      m.mustStore(arg, &d, sizeof d);
    }

    return;
  }

  case DARWIN_F_GET_PATH:
  case DARWIN_F_GET_PATH_NO_FIRMLINK: {
    std::string path;
    int e = machine.unlocked([&] { return hostDescriptorPath(fd, path); });

    if (e)
      return fail(e);

#ifndef __APPLE__
    // Linux marks the name of a removed file, Darwin gives the name alone.
    const std::string mark = " (deleted)";
    struct stat open, named;

    if (path.size() > mark.size() &&
        !path.compare(path.size() - mark.size(), mark.size(), mark) &&
        fstat(fd, &open) == 0 &&
        (stat(path.c_str(), &named) != 0 || named.st_dev != open.st_dev ||
         named.st_ino != open.st_ino)) {
      path.resize(path.size() - mark.size());
    }
#endif

    if (path.size() + 1 > 1024)
      return fail(ENAMETOOLONG);

    m.mustStore(arg, path.c_str(), path.size() + 1);
    return;
  }

  case DARWIN_F_FULL_FSYNC:
  case DARWIN_F_BARRIER_FSYNC:
#ifdef __APPLE__
    if (fcntl(fd, F_FULLFSYNC) < 0) {
#else
    if (machine.unlocked([&] { return fsync(fd); }) < 0) {
      struct stat st;

      if (errno == EINVAL && fstat(fd, &st) == 0)
        return fail(S_ISCHR(st.st_mode) ? ENODEV : EBADF);
#endif
      return fail(errno);
    }

    return;

  case DARWIN_F_FLUSH_DATA: // hints that do not change the result
  case DARWIN_F_RD_AHEAD:
  case DARWIN_F_NO_CACHE:
  case DARWIN_F_GLOBAL_NO_CACHE:
  case DARWIN_F_NO_DIRECT: {
    struct stat st;

    if (fstat(fd, &st) == 0 && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)))
      return fail(EBADF); // no vnodes

    return;
  }

  case DARWIN_F_PREALLOCATE:
    return preallocate(fd, (uint64_t)arg, ok);

  default: {
    // Darwin passes an unknown command of a vnode on to the file system:
    // ENOTTY. Pipes and sockets are no vnodes and fail with EBADF.
    struct stat st;

    if (cmd < 0)
      return fail(EINVAL);

    if (fstat(fd, &st) < 0)
      return fail(errno);

    return fail(S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) ? EBADF : ENOTTY);
  }
  }
}
