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

#include "core/host-wait.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "syscalls/iov.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/files/file-at.h"
#include "syscalls/files/host-stat.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/system-version.h"
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <vector>
#include <climits>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
// macho-runtime/libc/file/file-info.c: stat, access, realpath, getcwd, math
// functions, gmtime, pread. Returns a Darwin errno.
// Operation selectors passed by the runtime in the request block or third
// argument.
namespace {
enum class FileInfo : uint64_t {
  STAT = 0,
  LSTAT = 1,
  FSTAT = 2,
  ACCESS = 3,
  REALPATH = 4,
  GET_CWD = 5,
  PREAD = 6,
  EXECUTABLE_PATH = 7,
  DESCRIPTOR_PATH = 8,
  MATH = 9,
  GMTIME = 10,
  STAT_AT = 32, // fstatat: block of dirfd, path and flags in r0
};

enum class MathOp : uint64_t {
  ACOS = 0,
  ASIN = 1,
  ATAN = 2,
  COS = 3,
  COSH = 4,
  ERF = 5,
  LOG1P = 6,
  SINH = 7,
  TAN = 8,
  TANH = 9,
};

enum class FileOp : uint64_t {
  PREAD = 0,
  PWRITE = 1,
  FTRUNCATE = 2,
  RENAME = 3,
  CHMOD = 4,
  FCHMOD = 5,
  TRUNCATE = 6,
  UTIMENSAT = 7,
  RMDIR = 8,
  MKDIR = 9,
  MEM_AVAILABLE = 10,
  CHDIR = 11,
  LIST_DIR = 12,
  SYMLINK = 13,
  READLINK = 14,
  LINK = 15,
  READ_DIR = 16,
  ADVANCE_DIR = 17,
  PREADV = 18,
  PWRITEV = 19,
};

} // namespace

// Appends the entries of the directory FD to PACKED: u64 inode, u32 record
// length, u16 name length, u8 type, a byte of padding and the name with a NUL,
// padded to 8 bytes. The offset of FD does not change.
static bool packDirectory(int fd, std::vector<uint8_t> &packed) {
  LoaderFdLimit raised;
  int d = loaderFd(openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  off_t before = -1;

  // no search permission: a copy, which shares the offset
  if (d < 0 && errno == EACCES) {
    before = lseek(fd, 0, SEEK_CUR);
    d = loaderFd(fcntl(fd, F_DUPFD_CLOEXEC, 0));
  }

  DIR *dir = d < 0 ? nullptr : fdopendir(d);

  if (!dir) {
    int e = errno;

    if (d >= 0)
      close(d);

    errno = e;
    return false;
  }

  rewinddir(dir);
  // /dev/fd lists the descriptors of the program only.
  char link[64];
  ssize_t ln =
      readlink(fmt("/proc/self/fd/%d", d).c_str(), link, sizeof link - 1);
  link[ln < 0 ? 0 : ln] = 0;
  bool ownFds = link == fmt("/proc/%d/fd", (int)getpid());

  while (struct dirent *e = readdir(dir)) {
    if (ownFds && atoi(e->d_name) >= fdBase())
      continue;

    unsigned type = e->d_type;
    size_t namlen = strlen(e->d_name);

    if (type == DT_UNKNOWN) { // the file system does not say: ask
      struct stat st;

      if (fstatat(dirfd(dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        // the DT_ values are the S_IFMT bits shifted
        type = (st.st_mode & S_IFMT) >> 12;
      }
    }

    size_t reclen = 16 + ((namlen + 1 + 7) & ~(size_t)7);
    uint8_t rec[16] = {0};
    uint64_t ino = e->d_ino;
    uint32_t rl = (uint32_t)reclen;
    uint16_t nl = (uint16_t)namlen;
    memcpy(rec, &ino, 8);
    memcpy(rec + 8, &rl, 4);
    memcpy(rec + 12, &nl, 2);
    rec[14] = (uint8_t)type;
    size_t at = packed.size();
    packed.resize(at + reclen, 0);
    memcpy(packed.data() + at, rec, 16);
    memcpy(packed.data() + at + 16, e->d_name, namlen);
  }

  closedir(dir);

  if (before >= 0)
    lseek(fd, before, SEEK_SET);

  return true;
}

static size_t recordLength(const std::vector<uint8_t> &packed, size_t at) {
  uint32_t length;
  memcpy(&length, &packed[at + 8], 4);
  return length;
}

// MEM_AVAILABLE of the host (it counts the page cache that can be freed). Where
// there is no /proc/meminfo, the pages that sysconf reports as free, or half of
// the physical memory.
static int64_t availableMemory() {
#ifdef __linux__
  LoaderFdLimit raised;
  FILE *f = fopen("/proc/meminfo", "r");

  if (f) {
    char line[128];
    unsigned long long kb;

    while (fgets(line, sizeof line, f)) {
      if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
        fclose(f);
        return (int64_t)(kb * 1024);
      }
    }

    fclose(f);
  }
#endif
  long page = sysconf(_SC_PAGESIZE);

  if (page <= 0)
    page = 4096;

#ifdef _SC_AVPHYS_PAGES
  long pages = sysconf(_SC_AVPHYS_PAGES);

  if (pages > 0)
    return (int64_t)pages * page;
#endif
#ifdef _SC_PHYS_PAGES
  long phys = sysconf(_SC_PHYS_PAGES);

  if (phys > 0)
    return (int64_t)phys / 2 * page;
#endif
  return 1ll << 30;
}

void Syscalls::sysStat(uint64_t r0, uint64_t r1, uint64_t r2) {
  Memory &m = machine.mem();
  auto fail = [&](int e) { machine.setRet(fileError(e)); };
  const auto query = static_cast<FileInfo>(r2);

  switch (query) {
  case FileInfo::STAT:
  case FileInfo::LSTAT:
  case FileInfo::FSTAT:
  case FileInfo::STAT_AT: {
    int64_t v[20];
    int64_t a[3] = {darwin::AtFdCwd, 0, 0};
    int dirfd = AT_FDCWD, e;

    if (query == FileInfo::STAT_AT) {
      m.mustRead(r0, a, 24);

      uint8_t first = 0;
      bool absolute = m.read(a[1], &first, 1) && first == '/';

      if ((!absolute && !descriptors.hostDirectory(a[0], dirfd)) ||
          (a[2] & ~(int64_t)darwin::SYMLINK_NO_FOLLOW)) {
        machine.setRet(a[2] & ~(int64_t)darwin::SYMLINK_NO_FOLLOW
                           ? darwin::INVALID_ARGUMENT
                           : darwin::BAD_DESCRIPTOR);
        return;
      }

      e = hostStat(absolute ? AT_FDCWD : dirfd,
                   hostPathToRead(m.path(a[1])).c_str(),
                   (a[2] & darwin::SYMLINK_NO_FOLLOW) != 0, v);
    } else if (query == FileInfo::FSTAT) {
      if (descriptors.belongsToLoader((int)r0)) {
        machine.setRet(darwin::BAD_DESCRIPTOR);
        return;
      }

      e = hostStat((int)r0, nullptr, false, v);
    } else {
      e = hostStat(AT_FDCWD, hostPathToRead(m.path(r0)).c_str(),
                   query == FileInfo::LSTAT, v);
    }

    if (e) {
      machine.setRet(fileError(e));
      return;
    }

    m.mustStore(r1, v, sizeof v);
    break;
  }

  case FileInfo::ACCESS: { // access(path, mode)
    std::string path = r1 & W_OK ? m.path(r0) : hostPathToRead(m.path(r0));

    if (isClosedFdPath(path.c_str())) {
      fail(EBADF);
      return;
    }

    bool slash = false;

    if (isSystemVersionPath(path.c_str(), &slash)) {
      int e = slash ? ENOTDIR : accessSystemVersion((int)(r1 & 7));

      if (e) {
        fail(e);
        return;
      }
    } else if (access(path.c_str(), (int)(r1 & 7)) < 0) {
      fail(errno);
      return;
    }

    break;
  }

  case FileInfo::REALPATH:
  case FileInfo::GET_CWD:
  case FileInfo::EXECUTABLE_PATH:
  case FileInfo::DESCRIPTOR_PATH: {
    std::string path;

    if (query == FileInfo::DESCRIPTOR_PATH) {
      if (descriptors.belongsToLoader((int)r0)) {
        machine.setRet(darwin::BAD_DESCRIPTOR);
        return;
      }

      int e = hostDescriptorPath((int)r0, path);

      if (e) {
        fail(e);
        return;
      }
    } else if (query == FileInfo::GET_CWD) {
      char buf[4096];

      if (!getcwd(buf, sizeof buf)) {
        fail(errno);
        return;
      }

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

      if (!realpath(hostPathToRead(m.path(r0)).c_str(), buf)) {
        fail(errno);
        return;
      }

      path = buf;
    }

    if (path.size() + 1 > 1024) {
      machine.setRet(darwin::NAME_TOO_LONG);
      return;
    }

    m.mustStore(r1, path.c_str(), path.size() + 1);
    break;
  }

  // math functions in macho-runtime/clang/clang-time-math.c
  case FileInfo::MATH: {
    double xy[2];
    m.mustRead(r1, xy, 16);

    if (r0 >= 11) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    double x = xy[0], y = xy[1], res = 0;

    switch (static_cast<MathOp>(r0)) {
    case MathOp::ACOS:
      res = acos(x);
      break;

    case MathOp::ASIN:
      res = asin(x);
      break;

    case MathOp::ATAN:
      res = atan(x);
      break;

    case MathOp::COS:
      res = cos(x);
      break;

    case MathOp::COSH:
      res = cosh(x);
      break;

    case MathOp::ERF:
      res = erf(x);
      break;

    case MathOp::LOG1P:
      res = log1p(x);
      break;

    case MathOp::SINH:
      res = sinh(x);
      break;

    case MathOp::TAN:
      res = tan(x);
      break;

    case MathOp::TANH:
      res = tanh(x);
      break;

    default:
      res = atan2(x, y);
      break;
    }

    m.mustStore(r1, &res, 8);
    break;
  }

  case FileInfo::GMTIME: { // UTC, independent of host timezone
    int64_t stamp = (int64_t)m.readWord(r0, 8);
    time_t t = (time_t)stamp;
    struct tm tmv;

    if (!gmtime_r(&t, &tmv)) {
      machine.setRet(darwin::VALUE_TOO_LARGE);
      return;
    }

    int32_t v[8] = {tmv.tm_sec, tmv.tm_min,  tmv.tm_hour, tmv.tm_mday,
                    tmv.tm_mon, tmv.tm_year, tmv.tm_wday, tmv.tm_yday};
    m.mustStore(r1, v, sizeof v);
    break;
  }

  case FileInfo::PREAD: {
    int64_t a[3];
    m.mustRead(r0, a, 24);

    if (descriptors.belongsToLoader(a[0])) {
      machine.setRet(darwin::BAD_DESCRIPTOR);
      return;
    }

    if (a[2] < 0 || a[2] > (1ll << 31)) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    Bytes data(a[2]);
    ssize_t n = pread((int)a[0], data.mutableData(), data.size(), a[1]);

    if (n < 0) {
      fail(errno);
      return;
    }

    if (n)
      m.mustStore(r1, data.data(), n);

    break;
  }

  default:
    machine.setRet(darwin::INVALID_ARGUMENT);
    return;
  }

  machine.setRet(0);
}

// pwrite and pwritev of Darwin write at OFF also with O_APPEND, those of Linux
// append. Kernels before 6.9 have no flag for that and append.
static ssize_t writeAt(int fd, const iovec *iov, int count, off_t off) {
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

// pread, pwrite, ftruncate, rename, chmod, fchmod, truncate, utimensat, rmdir,
// mkdir, memory available, chdir
void Syscalls::sysFileops(uint64_t r0) {
  Memory &m = machine.mem();
  int64_t b[6];
  m.mustRead(r0, b, 48);
  int64_t op = b[0], fd = b[1], buf = b[2], count = b[3], off = b[4];
  const auto operation = static_cast<FileOp>(op);

  if (op >= 32) { // the calls of files/file-at.cpp
    machine.setRet(FileAt(machine, descriptors, files, r0, b).run());
    return;
  }

  if ((operation == FileOp::PREAD || operation == FileOp::PWRITE ||
       operation == FileOp::FTRUNCATE || operation == FileOp::FCHMOD ||
       operation == FileOp::LIST_DIR || operation == FileOp::READ_DIR ||
       operation == FileOp::ADVANCE_DIR || operation == FileOp::PREADV ||
       operation == FileOp::PWRITEV) &&
      descriptors.belongsToLoader(fd)) {
    machine.setRet(darwin::BAD_DESCRIPTOR);
    return;
  }

  int64_t result = 0;
  bool ok = true;

  switch (operation) {
  case FileOp::PREAD: {
    if (count < 0 || count > (1ll << 31)) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    HostBuffer data(m, buf, count, true);
    ssize_t n = unlocked(
        machine, [&] { return pread((int)fd, data.data(), count, off); });

    if (n < 0) {
      ok = false;
      break;
    }

    if (!data.filled(n)) {
      errno = EFAULT;
      ok = false;
    }

    result = n;
    break;
  }

  case FileOp::PWRITE: {
    HostBuffer data(m, buf, count, false);

    if (!data.valid()) {
      errno = EFAULT;
      ok = false;
      break;
    }

    iovec one = {data.data(), (size_t)count};
    ssize_t n =
        unlocked(machine, [&] { return writeAt((int)fd, &one, 1, off); });

    if (n < 0)
      ok = false;
    else
      result = n;

    break;
  }

  case FileOp::PREADV:
  // preadv and pwritev: FD, the struct iovec array, its length, the offset
  case FileOp::PWRITEV: {
    const bool reading = operation == FileOp::PREADV;
    HostIov iov;

    // Darwin needs a vector
    if (off < 0 || !count || !iov.load(machine, buf, count, reading)) {
      errno = iov.fault ? EFAULT : EINVAL;
      ok = false;
      break;
    }

    ssize_t n = unlocked(machine, [&] {
      return reading ? preadv((int)fd, iov.data(), iov.count(), off)
                     : writeAt((int)fd, iov.data(), iov.count(), off);
    });

    if (n < 0) {
      ok = false;
    } else if (reading && !iov.filled(n)) {
      errno = EFAULT;
      ok = false;
    } else {
      result = n;
    }

    break;
  }

  case FileOp::FTRUNCATE: {
    struct stat st;

    if (space.hasPrivateMaps() && fstat((int)fd, &st) == 0)
      space.beforeCut(st, (uint64_t)off);

    ok = ftruncate((int)fd, off) == 0;

    // Darwin ignores a new size of a device that is open for writing, Linux
    // refuses it.
    if (!ok && errno == EINVAL && off >= 0 && fstat((int)fd, &st) == 0 &&
        S_ISCHR(st.st_mode)) {
      ok = (fcntl((int)fd, F_GETFL) & O_ACCMODE) != O_RDONLY;
      errno = EINVAL;
    }

    m.filesCut();
    break;
  }

  case FileOp::RENAME: {
    std::string from = m.path(buf), to = m.path(count);

    ok = unlocked(machine, [&] { return rename(from.c_str(), to.c_str()); }) ==
         0;
    break;
  }

  case FileOp::CHMOD:
    ok = chmod(m.path(buf).c_str(), (mode_t)(off & 07777)) == 0;
    break;

  case FileOp::FCHMOD:
    ok = fchmod((int)fd, (mode_t)(off & 07777)) == 0;
    break;

  case FileOp::TRUNCATE: {
    struct stat st;

    if (space.hasPrivateMaps() && stat(m.path(buf).c_str(), &st) == 0)
      space.beforeCut(st, (uint64_t)off);

    ok = truncate(m.path(buf).c_str(), off) == 0;
    m.filesCut();
    break;
  }

  // utimensat: access and modification time in ns, -1 now, -2 unchanged
  case FileOp::UTIMENSAT: {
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
    ok = stat(path.c_str(), &st) == 0 &&
         utimensat(AT_FDCWD, path.c_str(), ts, 0) == 0;
    break;
  }

  case FileOp::RMDIR:
    ok = rmdir(m.path(buf).c_str()) == 0;
    break;

  case FileOp::MKDIR:
    ok = mkdir(m.path(buf).c_str(), (mode_t)(off & 07777)) == 0;
    break;

  case FileOp::CHDIR:
    ok = chdir(m.path(buf).c_str()) == 0;
    break;

  // every entry of the directory FD, packed
  // (macho-runtime/libc/file/file-extra.c); the result is the size
  case FileOp::LIST_DIR: {
    std::vector<uint8_t> packed;

    if (!packDirectory((int)fd, packed)) {
      ok = false;
      break;
    }

    result = (int64_t)packed.size();

    if (count >= result && result)
      m.mustStore(buf, packed.data(), (size_t)result);

    break;
  }

  // For getattrlistbulk: the entries from the offset OFF of the packed list on
  // that fit into COUNT bytes; the result is their size. The list is that of
  // the first call and stays until the descriptor is closed: the positions of a
  // host's directory can change when entries are removed (tmpfs of Linux before
  // 6.6).
  case FileOp::READ_DIR: {
    if (count < 0 || off < 0) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    Descriptors::Listing *listing = descriptors.listing((int)fd);

    if (!off || !listing) {
      std::vector<uint8_t> packed;

      if (!packDirectory((int)fd, packed)) {
        ok = false;
        break;
      }

      listing = &descriptors.addListing((int)fd);
      listing->packed.swap(packed);
      listing->last = 0;
    }

    const std::vector<uint8_t> &list = listing->packed;
    size_t from = (uint64_t)off < listing->last ? 0 : listing->last;

    // lseek of the program can point into a record
    while (from < list.size() && from < (uint64_t)off)
      from += recordLength(list, from);

    listing->last = from;
    size_t end = from;

    while (end < list.size() &&
           end + recordLength(list, end) - from <= (size_t)count) {
      end += recordLength(list, end);
    }

    if (end > from)
      m.mustStore(buf, list.data() + from, end - from);

    result = (int64_t)(end - from);
    break;
  }

  // Moves the offset of the directory FD from COUNT to OFF. The result is 0
  // when another thread moved it before.
  case FileOp::ADVANCE_DIR:
    result = lseek((int)fd, 0, SEEK_CUR) == (off_t)count;
    ok = !result || lseek((int)fd, (off_t)off, SEEK_SET) >= 0;
    break;

  case FileOp::SYMLINK: // symlink(target, linkpath)
    ok = symlink(m.cstring(buf).c_str(), m.path(count).c_str()) == 0;
    break;

  case FileOp::LINK: // link(existing, new)
    // Darwin links the file that a symbolic link names, Linux the symbolic link
    // itself.
    ok = linkat(AT_FDCWD, m.path(buf).c_str(), AT_FDCWD, m.path(count).c_str(),
                AT_SYMLINK_FOLLOW) == 0;
    break;

  case FileOp::READLINK: { // readlink(path, out at COUNT, size OFF); no NUL
    if (off < 0 || off > (1 << 20)) {
      machine.setRet(darwin::INVALID_ARGUMENT);
      return;
    }

    if (isSystemVersionPath(m.path(buf).c_str())) { // no link
      errno = EINVAL;
      ok = false;
      break;
    }

    std::vector<char> out((size_t)off + 1);
    // Darwin accepts a buffer of size 0 and returns 0; Linux fails with EINVAL.
    ssize_t n =
        readlink(m.path(buf).c_str(), out.data(), off ? (size_t)off : 1);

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

  // bytes of memory that a program can use, for host_statistics64
  case FileOp::MEM_AVAILABLE:
    result = availableMemory();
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
